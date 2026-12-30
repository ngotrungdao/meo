"""Run one Windows test tree with kernel limits and a separate watchdog."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import ctypes as c
from ctypes import wintypes as w
import os
import subprocess
import sys
import time


MiB = 1024 * 1024
MAX_PROCESSES = 12
kernel = c.WinDLL("kernel32", use_last_error=True)


def api(name, result, *arguments):
    function = getattr(kernel, name)
    function.restype = result
    function.argtypes = arguments
    return function


create = api("CreateJobObjectW", w.HANDLE, c.c_void_p, w.LPCWSTR)
configure = api("SetInformationJobObject", w.BOOL, w.HANDLE, c.c_int, c.c_void_p, w.DWORD)
query = api("QueryInformationJobObject", w.BOOL, w.HANDLE, c.c_int, c.c_void_p, w.DWORD, c.c_void_p)
assign = api("AssignProcessToJobObject", w.BOOL, w.HANDLE, w.HANDLE)
terminate = api("TerminateJobObject", w.BOOL, w.HANDLE, w.UINT)
close = api("CloseHandle", w.BOOL, w.HANDLE)
open_process = api("OpenProcess", w.HANDLE, w.DWORD, w.BOOL, w.DWORD)
handles = api("GetProcessHandleCount", w.BOOL, w.HANDLE, c.POINTER(w.DWORD))
image = api("QueryFullProcessImageNameW", w.BOOL, w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD))
memory = api("GlobalMemoryStatusEx", w.BOOL, c.c_void_p)
times = api("GetProcessTimes", w.BOOL, w.HANDLE, *([c.c_void_p] * 4))
usage = api("K32GetProcessMemoryInfo", w.BOOL, w.HANDLE, c.c_void_p, w.DWORD)
in_job = api("IsProcessInJob", w.BOOL, w.HANDLE, w.HANDLE, c.POINTER(w.BOOL))


class ProcessMemory(c.Structure):
    _fields_ = [("size", w.DWORD), ("faults", w.DWORD)] + [
        (name, c.c_size_t) for name in ("peak_rss", "rss", "peak_paged", "paged",
                                       "peak_nonpaged", "nonpaged", "pagefile",
                                       "peak_pagefile", "private")]


def process_sample(job, process, pid):
    member = w.BOOL()
    check(in_job(process, job, c.byref(member)))
    if not member.value:
        raise RuntimeError("Process identity changed during job sampling")
    created, ended, system, user = (c.c_uint64() for _ in range(4))
    check(times(process, c.byref(created), c.byref(ended), c.byref(system), c.byref(user)))
    path = c.create_unicode_buffer(32768)
    length = w.DWORD(len(path))
    check(image(process, 0, path, c.byref(length)))
    info = ProcessMemory(size=c.sizeof(ProcessMemory))
    check(usage(process, c.byref(info), info.size))
    return dict(identity=f"{pid}@{created.value}", image=Path(path.value).name,
                private_bytes=info.private, rss_bytes=info.rss, peak_rss_bytes=info.peak_rss)


class BasicLimits(c.Structure):
    _fields_ = [("process_time", c.c_int64), ("job_time", c.c_int64), ("flags", w.DWORD),
                ("low", c.c_size_t), ("high", c.c_size_t), ("processes", w.DWORD),
                ("affinity", c.c_size_t), ("priority", w.DWORD), ("scheduling", w.DWORD)]


class Limits(c.Structure):
    _fields_ = [("basic", BasicLimits), ("io", c.c_uint64 * 6),
                ("process_limit", c.c_size_t), ("job_limit", c.c_size_t),
                ("peak_process", c.c_size_t), ("peak_job", c.c_size_t)]


class Accounting(c.Structure):
    _fields_ = [("user", c.c_int64), ("kernel", c.c_int64), ("period", c.c_int64 * 2),
                ("faults", w.DWORD), ("total", w.DWORD), ("active", w.DWORD),
                ("terminated", w.DWORD), ("io", c.c_uint64 * 6)]


class Members(c.Structure):
    _fields_ = [("assigned", w.DWORD), ("count", w.DWORD), ("pids", c.c_size_t * MAX_PROCESSES)]


class Memory(c.Structure):
    _fields_ = [("length", w.DWORD), ("load", w.DWORD), ("physical", c.c_uint64),
                ("free", c.c_uint64), ("commit", c.c_uint64), ("available", c.c_uint64),
                ("virtual", c.c_uint64 * 3)]


def check(value):
    if not value:
        raise c.WinError(c.get_last_error())
    return value


def headroom():
    status = Memory(length=c.sizeof(Memory))
    check(memory(c.byref(status)))
    if min(status.free, status.available) < 4096 * MiB:
        raise RuntimeError("Less than 4 GiB physical or commit headroom")


def handle_count(job, trace, samples=None):
    members = Members()
    check(query(job, 3, c.byref(members), c.sizeof(members), None))
    count = 0
    for pid in members.pids[:members.count]:
        process = open_process(0x1000, False, pid)  # PROCESS_QUERY_LIMITED_INFORMATION
        if not process and c.get_last_error() == 87:
            continue  # exited between enumeration and OpenProcess
        check(process)
        try:
            value = w.DWORD()
            check(handles(process, c.byref(value)))
            count += value.value
            if samples is not None:
                samples.append(process_sample(job, process, pid))
            if trace is not None and pid not in trace:
                path = c.create_unicode_buffer(32768)
                length = w.DWORD(len(path))
                if image(process, 0, path, c.byref(length)):
                    trace.add(pid)
                    print(f"GUARD pid={pid} image={Path(path.value).name} handles={value.value}", flush=True)
        finally:
            check(close(process))
    return count


# This interpreter cannot start the requested command until assignment succeeds.
GATE = """import subprocess, sys
if sys.stdin.buffer.read(1) != b'1':
    sys.exit(125)
sys.exit(subprocess.call(sys.argv[1:], stdin=subprocess.DEVNULL))
"""


def run(command, *, timeout=300, memory_mb=512, handle_limit=2048, cwd=None, trace=False,
        observe=None, measure=None):
    headroom()
    c.set_last_error(0)
    job = check(create(None, r"Local\MeoTestGuard"))
    if c.get_last_error() == 183:
        close(job)
        raise RuntimeError("Another guarded test is running")
    worker = None
    try:
        limits = Limits()
        # KILL_ON_JOB_CLOSE | JOB_MEMORY | ACTIVE_PROCESS | JOB_TIME
        limits.basic.flags = 0x2000 | 0x200 | 8 | 4
        limits.basic.processes = MAX_PROCESSES
        limits.basic.job_time = 120 * 10_000_000
        limits.job_limit = memory_mb * MiB
        check(configure(job, 9, c.byref(limits), c.sizeof(limits)))
        rate = (w.DWORD * 2)(1 | 4, 1000)  # enable hard cap at 10% of machine CPU
        check(configure(job, 15, rate, c.sizeof(rate)))
        worker = subprocess.Popen([sys.executable, "-I", "-S", "-c", GATE, *command],
                                  cwd=cwd, stdin=subprocess.PIPE,
                                  creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS)
        check(assign(job, int(worker._handle)))
        worker.stdin.write(b"1")
        worker.stdin.close()
        start = report = time.monotonic()
        peak_handles = 0
        seen = set() if trace else None
        stats = Accounting()
        while True:
            now = time.monotonic()
            check(query(job, 8, c.byref(stats), c.sizeof(stats), None))
            check(query(job, 9, c.byref(limits), c.sizeof(limits), None))
            samples = [] if measure is not None else None
            peak_handles = max(peak_handles, handle_count(job, seen, samples))
            if measure is not None:
                measure(samples, stats.active, stats.total, limits.peak_job)
            cpu = (stats.user + stats.kernel) / 10_000_000
            if observe is not None:
                observe(now - start, stats.active, stats.total)
            if worker.poll() is not None and stats.active:
                # The launcher may have exited between the accounting query and poll.
                check(query(job, 8, c.byref(stats), c.sizeof(stats), None))
                if stats.active:
                    raise RuntimeError("Test left a surviving descendant")
            if now >= report or not stats.active:
                print(f"GUARD wall={now-start:.1f}s CPU={cpu:.2f}s peak_commit={limits.peak_job/MiB:.1f}MiB "
                      f"peak_sampled_handles={peak_handles} active={stats.active} started={stats.total}",
                      flush=True)
                report = now + 5
            headroom()
            for label, value, limit in (("handles", peak_handles, handle_limit),
                                        ("written bytes", stats.io[4], 1024 * MiB),
                                        ("process launches", stats.total, 1500)):
                if value > limit:
                    raise RuntimeError(f"Test exceeded {label} budget ({value} > {limit})")
            if now - start > timeout or cpu > 120:
                raise TimeoutError("Test exceeded elapsed or CPU time budget")
            if not stats.active:
                return worker.wait(timeout=2)
            time.sleep(0.1)
    finally:
        try:
            check(terminate(job, 125))
            end = time.monotonic() + 3
            remaining = Accounting()
            while True:
                check(query(job, 8, c.byref(remaining), c.sizeof(remaining), None))
                if not remaining.active:
                    break
                if time.monotonic() >= end:
                    raise RuntimeError("Job termination did not reach zero active processes")
                time.sleep(0.02)
            if observe is not None or measure is not None:
                print("GUARD cleanup active=0", flush=True)
        finally:
            close(job)
            if worker is not None:
                if not worker.stdin.closed:
                    worker.stdin.close()
                worker.wait(timeout=5)


def run_suite(command):
    path = os.environ.get("MEO_WINDOWS_GUARD_LOG")
    if not path:
        return run(command)

    from tests.infrastructure.windows_build_monitor import supervised
    return supervised(run, command, path)


if __name__ == "__main__":
    if not sys.argv[1:]:
        raise SystemExit("Expected a command")
    sys.exit(run_suite(sys.argv[1:]))
