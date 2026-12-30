"""L8.8.5 only. The only executable admitted is a fixed idle Python child."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import ctypes as c
import json
import os
import signal
import subprocess
import sys
import threading
import time

from tests.stdlib.network.tcp_host_counters import sample, port_range, windows_pressure, windows_tcp, MIB
from tests.stdlib.network.tcp_attribution import Attribution
from tests.stdlib.network.tcp_safety import Session, Hold, MAX_GAP_MS, HEADROOM, recovery_problem

HOST = {"win32": "windows", "linux": "wsl", "darwin": "macos"}[sys.platform]
IDLE = """import sys
if sys.platform != 'win32':
    import resource, signal
    resource.setrlimit(resource.RLIMIT_CPU, (2, 2))
    resource.setrlimit(resource.RLIMIT_NOFILE, (256, 256))
    signal.alarm(3)
if sys.stdin.buffer.read(1) != b'1':
    sys.exit(125)
sys.stdout.buffer.write(b'ready')
sys.stdout.buffer.flush()
sys.stdin.buffer.read(1)
"""


def log(stage, **fields):
    print(json.dumps(dict(stage=stage, **fields), separators=(",", ":")), flush=True)


def check_scope():
    name = Path("/proc/self/cgroup").read_text().strip().split("::", 1)[1]
    root = Path("/sys/fs/cgroup") / name.lstrip("/")
    for counter, ceiling in (("memory.max", 128 * MIB), ("memory.swap.max", 0), ("pids.max", 8)):
        if int((root / counter).read_text()) > ceiling:
            raise Hold(counter)
    quota, period = map(int, (root / "cpu.max").read_text().split())
    if quota * 2 > period or (root / "cgroup.procs").read_text().split() != [str(os.getpid())]:
        raise Hold("unisolated cgroup")
    return root


def thread_count(pid):
    from ctypes import wintypes as w
    k = c.windll.kernel32
    k.CreateToolhelp32Snapshot.restype = w.HANDLE
    handle = k.CreateToolhelp32Snapshot(4, 0)
    if handle == w.HANDLE(-1).value:
        raise Hold("thread snapshot")
    entry = (w.DWORD * 7)(28)
    count = 0
    try:
        if not k.Thread32First(w.HANDLE(handle), entry):
            raise Hold("thread enumeration")
        while True:
            count += int(entry[3] == pid)
            if not k.Thread32Next(w.HANDLE(handle), entry):
                if k.GetLastError() != 18:
                    raise Hold("incomplete thread enumeration")
                break
        return count
    finally:
        k.CloseHandle(w.HANDLE(handle))


class Tree:
    def __init__(self):
        self.child = self.job = None
        self.group_drained = False
        self.cpu = 0
        if HOST == "windows":

            from support import windows_test_guard as win
            self.win = win
            win.headroom()
            c.set_last_error(0)
            job = win.check(win.create(None, r"Local\MeoTestGuard"))
            try:
                if c.get_last_error() == 183:
                    raise Hold("guard already active")
                self.limits = limits = win.Limits()
                limits.basic.flags = 0x2000 | 0x200 | 8 | 4
                limits.basic.processes = 1
                limits.basic.job_time = 2 * 10_000_000
                limits.job_limit = 128 * MIB
                win.check(win.configure(job, 9, c.byref(limits), c.sizeof(limits)))
                rate = (win.w.DWORD * 2)(5, 1000)
                win.check(win.configure(job, 15, rate, c.sizeof(rate)))
            except BaseException:
                win.close(job)
                raise
            self.job = job
        elif HOST == "wsl":
            self.scope = check_scope()
        elif not hasattr(os, "killpg") or not hasattr(c.CDLL(None), "proc_listpids"):
            raise Hold("no process group control")

    def start(self):
        self.child = p = subprocess.Popen([sys.executable, "-I", "-S", "-c", IDLE],
                                          stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                          start_new_session=HOST != "windows")
        if self.job:
            self.win.check(self.win.assign(self.job, int(p._handle)))
        elif os.getpgid(p.pid) != p.pid:
            raise Hold("process group mismatch")
        p.stdin.write(b"1")
        p.stdin.flush()
        # Do not block the supervisor waiting for guest output.

    def counters(self):
        p = self.child
        if not p or p.poll() is not None:
            if self.job:
                w = self.win
                stats = w.Accounting()
                w.check(w.query(self.job, 8, c.byref(stats), c.sizeof(stats), None))
                if stats.active:
                    raise Hold("surviving job processes")
                self.cpu = (stats.user + stats.kernel) // 10000
            elif p and not self.group_drained:
                try:
                    os.killpg(p.pid, 0)
                except ProcessLookupError:
                    pass
                else:
                    raise Hold("surviving process group")
                if HOST == "wsl":
                    check_scope()
                self.group_drained = True
            return dict(cpu_ms=self.cpu, tree_mib=0, handles=0, threads=0, processes=0)
        pid = p.pid
        if self.job:
            w = self.win
            stats = w.Accounting()
            w.check(w.query(self.job, 8, c.byref(stats), c.sizeof(stats), None))
            w.check(w.query(self.job, 9, c.byref(self.limits), c.sizeof(self.limits), None))
            cpu = (stats.user + stats.kernel) // 10000
            mem = self.limits.peak_job
            handles, threads, procs = w.handle_count(self.job, None), thread_count(pid), stats.active
        elif HOST == "wsl":
            root = Path("/proc") / str(pid)
            if set((self.scope / "cgroup.procs").read_text().split()) != {str(pid), str(os.getpid())}:
                raise Hold("unexpected cgroup members")
            stat = (root / "stat").read_text().rsplit(")", 1)[1].split()
            cpu = (int(stat[11]) + int(stat[12])) * 1000 // os.sysconf("SC_CLK_TCK")
            mem = int((root / "statm").read_text().split()[1]) * os.sysconf("SC_PAGE_SIZE")
            handles = len(list((root / "fd").iterdir()))
            threads, procs = int(stat[17]), 1
        else:
            lib = c.CDLL(None)
            task = c.create_string_buffer(96)
            if lib.proc_pidinfo(pid, 4, 0, task, 96) != 96:
                raise Hold("task info")
            mem, user, kernel = (c.c_uint64.from_buffer(task, i).value for i in (8, 16, 24))
            cpu = (user + kernel) // 1000000
            threads = c.c_int.from_buffer(task, 84).value
            fds = c.create_string_buffer(257 * 8)
            size = lib.proc_pidinfo(pid, 1, 0, fds, len(fds))
            if size <= 0 or size % 8:
                raise Hold("descriptor count")
            handles = size // 8
            members = (c.c_int * 3)()
            procs = lib.proc_listpids(2, pid, members, c.sizeof(members)) // 4
            if members[0] != pid:
                raise Hold("incomplete process group")
        if min(mem, handles, threads, procs) <= 0:
            raise Hold("incomplete child telemetry")
        self.cpu = cpu
        return dict(cpu_ms=cpu, tree_mib=(mem + MIB - 1) // MIB,
                    handles=handles, threads=threads, processes=procs)

    def drain(self):
        p = self.child
        p.stdin.close()
        if p.wait(timeout=0.15) != 0 or p.stdout.read(16) != b"ready":
            raise Hold("child did not acknowledge")

    def close(self):
        p = self.child
        try:
            if self.job:
                self.win.check(self.win.terminate(self.job, 125))
            elif p and not self.group_drained:
                try:
                    os.killpg(p.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
            if p:
                if not p.stdin.closed:
                    p.stdin.close()
                try:
                    p.wait(timeout=2)
                finally:
                    p.stdout.close()
            if self.counters()["processes"]:
                raise Hold("cleanup")
            log("cleanup", active=0)
        finally:
            if self.job:
                self.win.close(self.job)


class Watchdog:
    """Separate heartbeat deadline for the single fixed, pipe-gated child."""
    def __init__(self, tree):
        self.tree = tree
        self.done = threading.Event()
        self.expired = False
        self.beat()
        self.worker = threading.Thread(target=self.watch, daemon=True)

    def beat(self):
        self.deadline = time.monotonic() + MAX_GAP_MS / 1000

    def watch(self):
        while not self.done.wait(max(0, self.deadline - time.monotonic())):
            if time.monotonic() >= self.deadline:
                self.expired = True
                p = self.tree.child
                if p is not None and p.poll() is None:
                    p.kill()
                return

    def stop(self):
        self.done.set()
        self.worker.join(timeout=1)
        if self.expired or self.worker.is_alive():
            raise Hold("watchdog heartbeat lost")


def run(loss_control=False, passive=False):
    ports = port_range()
    monitor = Session(HOST)
    attribution = Attribution(log) if HOST == "windows" else None
    tree = Tree()
    try:
        log("guard", host=HOST, ports=ports, pid=os.getpid(), loss_control=loss_control,
            passive=passive)
        origin = None
        while True:
            before = time.monotonic_ns()
            snapshot = {} if attribution else None
            row = sample(None, ports, snapshot)
            row.update(tree.counters())
            if attribution:
                attribution.collect(row, "idle", origin=origin, snapshot=snapshot)
            now = time.monotonic_ns()
            if origin is None:
                origin = now
            row.update(ms=(now - origin) // 1000000, contained=1)
            log("idle", collection_us=(now - before) // 1000, **row)
            if monitor.observe(row):
                break
            time.sleep(0.14)
        log("baseline", samples=len(monitor.idle), admission_ms=monitor.last_ms,
            quiet_ms=monitor.last_ms - monitor.quiet_since, **monitor.base)
        if passive:
            log("passive-complete", child_started=False)
            return
        monitor.begin()
        start = now
        watchdog = Watchdog(tree)

        def record(phase):
            pid = tree.child.pid if phase == "run" else None
            snapshot = {} if attribution and phase == "recover" else None
            row = sample(pid, ports, snapshot)
            row.update(tree.counters())
            if attribution:
                attribution.remaining = phase != "run" and any(row[k] for k in monitor.current.resources)
                attribution.collect(row, phase, pid, start, snapshot=snapshot)
            if phase == "run" and row["processes"] != 1:
                raise Hold("missing child")
            stamp = time.monotonic_ns()
            row.update(ms=(stamp - start) // 1000000, contained=1)
            if phase == "recover":
                elapsed = (stamp - drain) // 1000000
                if elapsed >= 5000 and not recovery_problem(monitor.base, row):
                    phase = "final"
            if loss_control and phase == "run":
                del row["handles"]
            log(phase, **row)
            monitor.sample(phase, row)
            watchdog.beat()
            return stamp

        watchdog.worker.start()
        try:
            tree.start()
            for _ in range(3):
                time.sleep(0.065)
                record("run")
            tree.drain()
            drain = record("drain")
        finally:
            watchdog.stop()
        for _ in range(340):
            time.sleep(0.09)
            record("recover")
            if monitor.current.phase == "final":
                break
        peak = monitor.finish()
    except Hold as error:
        if attribution:
            attribution.report_stop(error, monitor.trigger)
        if not loss_control or str(error) != "missing or invalid telemetry" or not monitor.failure:
            raise
        log("expected-stop", reason=monitor.failure)
        return
    finally:
        tree.close()
    if loss_control:
        raise Hold("missed telemetry alarm")
    log("pass", peak=peak)


def wsl():
    if HOST != "windows":
        raise Hold("Windows supervisor required")
    cmd = ["wsl.exe", "--exec", "systemd-run", "--user", "--quiet", "--wait", "--pipe",
           "--collect", "--same-dir"]
    # Sampling procfs over 60–90 s needs its own allowance. The child
    # independently lowers both CPU limits to two seconds before the gate.
    for limit in ("MemoryMax=128M", "MemorySwapMax=0", "TasksMax=8", "CPUQuota=50%",
                  "RuntimeMaxSec=130", "LimitNOFILE=256", "LimitCPU=8", "KillMode=control-group"):
        cmd += ["-p", limit]
    cmd += ["/usr/bin/python3", "-B", "tests/stdlib/network/check_tcp_guard.py"]
    pressure = windows_pressure()
    if min(pressure["win_available_mib"], pressure["win_commit_free_mib"]) < HEADROOM:
        raise Hold("Windows headroom")
    attribution = Attribution(log)
    phase = "idle"
    with subprocess.Popen(cmd, text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE) as p:
        passed = False
        try:
            for line in p.stdout:
                if line.strip() == "PRESSURE":
                    pressure = windows_pressure()
                    snapshot = {} if phase in ("idle", "recover") else None
                    if snapshot is not None:
                        windows_tcp(None, snapshot)
                    attribution.collect(pressure, phase, snapshot=snapshot)
                    p.stdin.write(json.dumps(pressure) + "\n")
                    p.stdin.flush()
                else:
                    print(line, end="", flush=True)
                    marker = json.loads(line)["stage"]
                    if marker == "baseline":
                        phase = "run"
                    elif marker == "drain":
                        phase = "recover"
                    passed |= marker == "pass"
        finally:
            p.stdin.close()
        status = p.wait(timeout=3)
        if status or not passed:
            raise Hold(f"WSL supervisor exited {status}, complete={passed}")


if __name__ == "__main__":
    try:
        if sys.argv[1:] == ["--wsl"]:
            wsl()
        elif sys.argv[1:] == ["--passive"] and HOST == "windows":
            run(passive=True)
        elif sys.argv[1:] == ["--lost-sample"] and HOST != "wsl":
            run(loss_control=True)
        elif sys.argv[1:]:
            raise Hold("no workload arguments accepted")
        else:
            run()
    except Exception as error:
        log("hold", reason=str(error))
        raise
