"""Windows private commit observations. Evidence only, never clearance to continue."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import ctypes as c
import ntpath
import os
import time
from collections import deque
from statistics import median_low

from tests.stdlib.network.tcp_safety import Hold

MIB = 1 << 20


def private_commit(images=None):
    """Read accessible processes with limited query rights. Avoid paths and command lines."""
    from ctypes import wintypes as w
    if c.sizeof(c.c_void_p) != 8:
        raise Hold("expected 64-bit Windows")
    k, ps = c.windll.kernel32, c.windll.psapi
    k.OpenProcess.restype = w.HANDLE
    ids = (w.DWORD * 4096)()
    size = w.DWORD()
    if not ps.EnumProcesses(ids, c.sizeof(ids), c.byref(size)) or size.value >= c.sizeof(ids):
        raise Hold("incomplete process inventory")
    rows = {}
    if images is not None:
        path = c.create_unicode_buffer(32768)
    missing = 0
    for pid in ids[:size.value // 4]:
        handle = w.HANDLE(k.OpenProcess(0x1000, False, pid))
        if not handle:
            missing += 1
            continue
        try:
            created, ended, kernel, user = (c.c_uint64() for _ in range(4))
            # PROCESS_MEMORY_COUNTERS_EX on x64 has two DWORDs followed by nine SIZE_Ts.
            counters = (c.c_uint64 * 10)()
            if not (k.GetProcessTimes(handle, c.byref(created), c.byref(ended),
                                      c.byref(kernel), c.byref(user)) and
                    ps.GetProcessMemoryInfo(handle, counters, c.sizeof(counters))):
                missing += 1
                continue
            key = f"{pid}@{created.value}"
            rows[key] = counters[9]
            if images is not None:
                length = w.DWORD(len(path))
                if k.QueryFullProcessImageNameW(handle, 0, path, c.byref(length)):
                    images[key] = ntpath.basename(path.value)
        finally:
            if not k.CloseHandle(handle):
                raise Hold("process handle close failed")
    return rows, missing


def owner_counts(snapshot, rows):
    # Read the processes AFTER the TCP table. A newer process cannot own an
    # earlier entry, even if Windows has already recycled the numeric PID.
    known = {}
    for key in rows:
        pid, created = map(int, key.split("@"))
        if pid and 0 < created <= snapshot["before"]:
            known[pid] = key
    return {known.get(pid, f"{pid}@unknown"): counts
            for pid, counts in snapshot["owners"].items()}


def partition(rows, supervisor, child):
    own = job = None
    external = {}
    for key, value in rows.items():
        pid = int(key.split("@", 1)[0])
        if pid == supervisor:
            own = value
        elif pid == child:
            job = value
        else:
            external[key] = value
    if own is None or (child is not None and job is None):
        raise Hold("missing supervisor or child private commit")
    return own, job, external


def compare(previous, current):
    """Never charge a new process for an older instance with the same PID."""
    old, new = previous["external"], current["external"]
    common = old.keys() & new.keys()
    delta = {k: new[k] - old[k] for k in common}
    return dict(limit_delta_mib=current["limit"] - previous["limit"],
                committed_delta_mib=current["committed"] - previous["committed"],
                supervisor_delta_bytes=current["supervisor"] - previous["supervisor"],
                matched_external_delta_bytes=sum(delta.values()),
                appeared=len(new.keys() - old.keys()), disappeared=len(old.keys() - new.keys()),
                largest_changes=sorted(((k, v) for k, v in delta.items() if abs(v) >= MIB),
                                       key=lambda pair: (-abs(pair[1]), pair[0]))[:5])


def classification(reason, remaining, delta):
    """A finding labels the stop. Only the safety monitor can accept a run."""
    if remaining:
        return "outstanding test resources"
    if delta and ("commit" in reason or "available_mib" in reason):
        if delta["limit_delta_mib"] < 0:
            return "system commit limit fell"
        if delta["matched_external_delta_bytes"] >= MIB:
            return "external growth observed"
    return "inconclusive"


def interval_change(readings, trigger):
    """Compare representative snapshots from the two endpoint buckets."""
    start, end, width = (trigger[k] for k in ("first_ms", "last_ms", "width_ms"))
    endpoints = []
    for low in (start, end - width):
        group = [(ms, record) for ms, record in readings if low <= ms < low + width]
        if not group:
            return None
        middle = median_low(record["committed"] for _, record in group)
        endpoints.append(next(pair for pair in group if pair[1]["committed"] == middle))
    (left, first), (right, last) = endpoints
    return dict(compare(first, last), first_sample_ms=left, last_sample_ms=right,
                inaccessible=[first["unavailable"], last["unavailable"]])


class Attribution:
    def __init__(self, emit):
        self.emit = emit
        self.start = time.monotonic_ns()
        self.reference = self.delta = None
        self.last = None
        self.phase = None
        self.remaining = None
        self.readings = deque(maxlen=32)
        self.owners = None

    def collect(self, row, phase, child=None, origin=None, snapshot=None):
        now = time.monotonic_ns()
        interval = 1000000000 if phase == "idle" else 250000000
        owners = snapshot["owners"] if snapshot is not None else None
        if self.phase == phase and now - self.last < interval and owners == self.owners:
            return
        images = {} if snapshot is not None else None
        rows, missing = private_commit(images)
        details = {}
        if snapshot is not None:
            details.update(images=images, tcp_by_owner=owner_counts(snapshot, rows),
                           unnamed=len(rows) - len(images))
        self.owners = owners
        own, job, external = partition(rows, os.getpid(), child)
        current = dict(committed=row["win_committed_mib"], limit=row["win_commit_limit_mib"],
                       supervisor=own, child=job, external=external, unavailable=missing)
        if self.phase != phase and phase in ("run", "drain"):
            self.reference = current
        if self.reference is None:
            self.reference = current
        self.delta = compare(self.reference, current)
        if phase == "run" and self.phase != phase:
            self.readings.clear()
        ms = (now - (origin if origin is not None else self.start)) // 1000000
        if snapshot is not None and origin is None and self.last is None:
            ms = 0
        self.readings.append((ms, current))
        self.emit("attribution", phase=phase, elapsed_ms=ms,
                  duration_ms=(time.monotonic_ns() - now) // 1000000,
                  supervisor_pid=os.getpid(), child_pid=child, **current, change=self.delta,
                  **details)
        self.last, self.phase = now, phase

    def report_stop(self, reason, trigger=None):
        change = interval_change(self.readings, trigger) if trigger else self.delta
        self.emit("attribution-stop", finding=classification(str(reason), self.remaining, change),
                  trigger=trigger, change=change, decision="hold")
