"""Freeze observable meo-bind behavior without altering the installed executable."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import sys
import ctypes

COMMANDS = "draft sample inspect verify-constants review review-diff generate generate-package generate-support pin build verify stage verify-release".split()
LEDGER = b"meo-bind: live tables=0 children=0 directories=0"


def check(code, out, err, files, expected):
    if err.splitlines()[-1:] != [LEDGER] or (code, out, err, files) != expected:
        raise ValueError("reference output or cleanup changed")


def check_closed(fd):
    import errno
    try:
        os.fstat(fd)
    except OSError as exc:
        if exc.errno == errno.EBADF:
            return
        raise
    raise ValueError("native descriptor still open")


def handles():
    if os.name != "nt":
        return len(os.listdir("/dev/fd" if sys.platform == "darwin" else "/proc/self/fd"))
    count = ctypes.c_ulong()
    if not ctypes.windll.kernel32.GetProcessHandleCount(ctypes.c_void_p(-1), ctypes.byref(count)):
        raise ctypes.WinError()
    return count.value


def peak_bytes(child):
    if os.name != "nt":
        import resource
        return resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss * (1 if sys.platform == "darwin" else 1024)
    from ctypes import wintypes as w

    class Counters(ctypes.Structure):
        _fields_ = [("cb", w.DWORD), ("faults", w.DWORD), ("peak", ctypes.c_size_t),
                    ("rest", ctypes.c_size_t * 7)]
    data = Counters()
    data.cb = ctypes.sizeof(data)
    if not ctypes.windll.psapi.GetProcessMemoryInfo(w.HANDLE(int(child._handle)), ctypes.byref(data), data.cb):
        raise ctypes.WinError()
    return data.peak


def freeze(binary, root):
    # Deliberately skip close at the checkpoint, then repair the test leak.
    fd = os.open(os.devnull, os.O_RDONLY)
    try:
        try:
            check_closed(fd)
        except ValueError:
            pass
        else:
            raise RuntimeError("missed open native descriptor")
    finally:
        os.close(fd)
    check_closed(fd)

    def invoke(*argv):
        start = time.monotonic_ns()
        with subprocess.Popen([binary, *argv], cwd=root, env=dict(os.environ, MEO_BIND_REPORT="1"),
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE) as child:
            try:
                out, err = child.communicate(timeout=30)
            except subprocess.TimeoutExpired:
                child.kill()
                child.communicate()
                raise
            p = subprocess.CompletedProcess(argv, child.returncode, out, err)
            report["peak_child_bytes"] = max(report["peak_child_bytes"], peak_bytes(child))
        elapsed = (time.monotonic_ns() - start) / 1e6
        files = {str(f.relative_to(root)): f.read_bytes() for f in root.rglob("*") if f.is_file()}
        if any(root.glob(".stage-*")) or p.stderr.splitlines()[-1:] != [LEDGER]:
            raise RuntimeError((argv, p.stderr))
        return (p.returncode, p.stdout, p.stderr, files), elapsed

    report = {"executable": binary.stat().st_size, "commands": {}, "peak_child_bytes": 0}
    invoke("--help")  # Warm up process accounting before checking harness-owned handles.
    before = handles()
    for cmd in [*COMMANDS, "--help", "-h"]:
        base, elapsed = invoke(cmd)
        if base[0] != int(cmd in COMMANDS) or base[3]:
            raise RuntimeError((cmd, base))
        if cmd in COMMANDS and b"wrong argument count" not in base[2]:
            raise RuntimeError(base)
        check(*invoke(cmd)[0], base)
        report["commands"][cmd] = dict(ms=elapsed, exit=base[0], stdout=base[1].decode(), stderr=base[2].decode())
    (root / "previous").write_bytes(b"preserve")
    args = ("generate-support", "bad.txt", "--prefix", "Probe", "--slots", "2")
    base, _ = invoke(*args)
    if base[0] != 1 or base[3] != {"previous": b"preserve"}:
        raise RuntimeError(base)
    for changed in [(0, *base[1:]), (1, b"extra", *base[2:]), (1, base[1], LEDGER, base[3]),
                    (1, base[1], base[2].replace(b"children=0", b"children=1"), base[3]),
                    (*base[:3], {"previous": b"damaged"})]:
        try:
            check(*changed, base)
        except ValueError:
            continue
        raise RuntimeError("negative control escaped")
    duplicate = (*args, "--slots", "4")
    first, _ = invoke(*duplicate)
    check(*invoke(*duplicate)[0], first)
    if first[0] != 1 or first[3] != base[3]:
        raise RuntimeError(first)
    report["repeated"] = first[2].decode()
    good, elapsed = invoke("generate-support", "probe.h", "--prefix", "Probe", "--slots", "2")
    if good[0] or good[3].get("previous") != b"preserve":
        raise RuntimeError(good)
    data = good[3]["probe.h"]
    if hashlib.sha256(data).hexdigest() != "f747adca3514ac9611d94f4eb8ced13b2bc14a510016e22b14d6d33482dde19b":
        raise RuntimeError("support header differs from the approved reference")
    report["support"] = dict(ms=elapsed, bytes=len(data), sha256=hashlib.sha256(data).hexdigest())
    report["handles_before"] = before
    report["handles_after"] = handles()
    if before != report["handles_after"] or not report["peak_child_bytes"]:
        raise RuntimeError("baseline child accounting failed")
    report["workspace_bytes"] = sum(len(v) for v in good[3].values())
    print("observed child peak", report["peak_child_bytes"], "harness handles", before,
          report["handles_after"], "retained disk bytes", report["workspace_bytes"])
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    exe = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="phase20 baseline ") as folder:
        result = freeze(exe.with_name("meo-bind" + exe.suffix), Path(folder))
    args.report.parent.mkdir(exist_ok=True, parents=True)
    args.report.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print("PASS 14 command errors, help, support output, rollback and six detection controls", result["support"])
