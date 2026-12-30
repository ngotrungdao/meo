"""Read-only host observations for L8.8. Never persist endpoint identities."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import ctypes as c
import json
import struct
import subprocess
import sys
import time

from tests.stdlib.network.tcp_safety import Hold

MIB = 1 << 20


def windows_pressure():
    # PERFORMANCE_INFORMATION on x64, including the alignment after cb.
    info = (c.c_uint64 * 13)()
    if not c.windll.psapi.GetPerformanceInfo(info, c.sizeof(info)):
        raise Hold("GetPerformanceInfo")
    page = info[10]
    if page not in (4096, 16384, 65536) or info[7] != info[8] + info[9]:
        raise Hold("Windows page size")
    return dict(win_available_mib=info[5] * page // MIB,
                win_commit_limit_mib=info[2] * page // MIB,
                win_committed_mib=info[1] * page // MIB,
                win_commit_free_mib=(info[2] - info[1]) * page // MIB,
                win_paged_mib=info[8] * page // MIB,
                win_nonpaged_mib=info[9] * page // MIB,
                win_pool_mib=(info[8] + info[9]) * page // MIB)


TCP_STATES = ("unknown", "closed", "listen", "syn_sent", "syn_received", "established",
              "fin_wait_1", "fin_wait_2", "close_wait", "closing", "last_ack",
              "time_wait", "delete_tcb")


def windows_tcp(pid, snapshot=None):
    states = []
    owned = 0
    if snapshot is not None:
        # Windows FILETIME before either table read bounds PID reuse.
        snapshot.update(before=time.time_ns() // 100 + 116444736000000000, owners={})
    for family, width, state_offset, port_offset in ((2, 24, 0, 8), (23, 56, 48, 20)):
        size = c.c_uint32(MIB)
        buf = c.create_string_buffer(size.value)
        rc = c.windll.iphlpapi.GetExtendedTcpTable(buf, c.byref(size), 0, family, 5, 0)
        if rc:
            raise Hold(f"TCP table unavailable ({family}, {rc})")
        count = struct.unpack_from("<I", buf)[0]
        if 4 + count * width > len(buf):
            raise Hold("invalid TCP table")
        for i in range(count):
            start = 4 + width * i
            state = struct.unpack_from("<I", buf, start + state_offset)[0]
            owner = struct.unpack_from("<I", buf, start + width - 4)[0]
            port = struct.unpack_from("!H", buf, start + port_offset)[0]
            states.append((port, state == 11))
            owned += int(owner == pid and state != 11)
            if snapshot is not None:
                counts = snapshot["owners"].setdefault(owner, {})
                name = TCP_STATES[state] if state < len(TCP_STATES) else "unknown"
                counts[name] = counts.get(name, 0) + 1
    return states, owned


def command(*args):
    return subprocess.check_output(args, timeout=1, text=True)


def sample(pid, ports, snapshot=None):
    if sys.platform == "win32":
        row = windows_pressure()
        row.update(available_mib=row["win_available_mib"], kernel_mib=row["win_pool_mib"])
        states, owned = windows_tcp(pid, snapshot)
    elif sys.platform == "linux":
        mem = {line.split(":")[0]: int(line.split()[1]) for line in
               Path("/proc/meminfo").read_text().splitlines()}
        row = dict(available_mib=mem["MemAvailable"] // 1024, kernel_mib=mem["Slab"] // 1024)
        print("PRESSURE", flush=True)
        row.update(json.loads(sys.stdin.readline(512)))
        states = []
        for name in ("tcp", "tcp6"):
            with open("/proc/net/" + name) as table:
                if "local_address" not in next(table):
                    raise Hold("unrecognized procfs table")
                for line in table:
                    fields = line.split()
                    states.append((int(fields[1].split(":")[1], 16), fields[3] == "06"))
        owned = 0
        if pid:
            for fd in Path(f"/proc/{pid}/fd").iterdir():
                owned += int(str(fd.readlink()).startswith("socket:"))
    else:
        lines = command("/usr/bin/vm_stat").splitlines()
        page = int(lines[0].split()[-2])
        vm = {key: int(value.strip().rstrip(".")) for key, value in
              (line.split(":", 1) for line in lines[1:] if ":" in line)}
        row = dict(available_mib=(vm["Pages free"] + vm["Pages inactive"]) * page // MIB,
                   kernel_mib=vm["Pages wired down"] * page // MIB)
        states = []
        table = command("/usr/sbin/netstat", "-an", "-p", "tcp")
        if "Local Address" not in table:
            raise Hold("missing macOS TCP counters")
        for line in table.splitlines():
            fields = line.split()
            if fields and fields[0].startswith("tcp"):
                port = fields[3].rsplit(".", 1)[-1]
                states.append((0 if port == "*" else int(port), fields[5] == "TIME_WAIT"))
        owned = 0
        if pid:
            fds = (c.c_int * 514)()
            size = c.CDLL(None).proc_pidinfo(pid, 1, 0, fds, c.sizeof(fds))
            if size <= 0 or size >= c.sizeof(fds) or size % 8:
                raise Hold("incomplete descriptor table")
            owned = sum(fds[i] == 2 for i in range(1, size // 4, 2))
    low, high = ports
    used = {port for port, _ in states if low <= port <= high}
    wait = sum(flag for _, flag in states)
    row.update(tcp_live=len(states) - wait, time_wait=wait, sockets=owned,
               ports_pct=(100 * len(used) + high - low) // (high - low + 1))
    return row


def port_range():
    if sys.platform == "linux":
        ports = list(map(int, Path("/proc/sys/net/ipv4/ip_local_port_range").read_text().split()))
    elif sys.platform == "darwin":
        ports = list(map(int, command("/usr/sbin/sysctl", "-n", "net.inet.ip.portrange.first",
                                      "net.inet.ip.portrange.last").split()))
    else:
        ports = []
        for family in ("ipv4", "ipv6"):
            output = command("netsh.exe", "interface", family, "show", "dynamicportrange", "protocol=tcp")
            low, count = [int(line.split(":")[-1]) for line in output.splitlines() if ":" in line]
            if ports and ports != [low, low + count - 1]:
                raise Hold("different port ranges")
            ports = [low, low + count - 1]
    if len(ports) != 2 or not 0 < ports[0] <= ports[1] <= 65535:
        raise Hold("invalid port range")
    return ports
