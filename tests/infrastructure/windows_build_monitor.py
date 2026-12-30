"""Windows build/test supervision. No TCP workload or child launch on import."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import json
import time
from collections import deque
from statistics import median_low

from tests.stdlib.network.tcp_host_counters import port_range, sample
from tests.stdlib.network.tcp_attribution import Attribution
from tests.stdlib.network.tcp_safety import MAX_GAP_MS, Session, pressure_fields, recovery_problem


TOOLS = {"meo.exe", "clang.exe", "ld.lld.exe", "lld-link.exe"}


def phase_of(processes, active):
    # Unknown, mixed and short-lived children get runtime treatment.
    names = {p["image"].lower() for p in processes} - {"python.exe", "python3.exe"}
    if len(processes) == active and names and names <= TOOLS:
        return "build"
    return "runtime"


class Trends:
    """Keep host pool trends continuous. Compare headroom within like phases."""
    def __init__(self, session):
        self.session = session
        self.series = {}
        self.history = {}

    def add(self, phase, ms, row):
        for key, sign in pressure_fields("windows").items():
            label = ("host" if sign > 0 else phase, key)
            start, readings = self.series.setdefault(label, (ms, []))
            if ms - start >= 1000:
                self.push(label, median_low(readings))
                readings = []
                self.series[label] = (start + 1000, readings)
            readings.append(sign * row[key])

    def push(self, label, value):
        points = self.history.setdefault(label, deque(maxlen=4))
        points.append(value)
        self.session.trend(label[1], list(points))

    def transition(self, previous):
        # Never count a partial second as a full second. Keep completed
        # same-phase medians across tool invocations, including short builds.
        for label in list(self.series):
            if label[0] == previous:
                del self.series[label]


class BuildMonitor:
    def __init__(self, stream):
        self.stream = stream
        self.session = Session("windows")
        self.trends = Trends(self.session)
        self.ports = port_range()
        self.phase = None
        self.origin = self.last = None
        self.build = []
        self.tools = set()
        self.max_private = {}
        self.background = Attribution(self.log)

    def log(self, stage, **data):
        print(json.dumps(dict(stage=stage, **data), separators=(",", ":")),
              file=self.stream, flush=True)

    def read(self, phase, **data):
        snapshot = {} if phase in ("idle", "recovery") else None
        row = sample(None, self.ports, snapshot)
        if snapshot is not None:
            self.background.collect(row, phase, origin=self.origin, snapshot=snapshot)
        now = time.monotonic_ns()
        if self.origin is None:
            self.origin = now
        ms = (now - self.origin) // 1000000
        self.log(phase, ms=ms, **row, **data)
        if self.last is not None and now - self.last > MAX_GAP_MS * 1000000:
            self.session.stop("sampling gap")
        self.last = now
        row.update(ms=ms, contained=1, processes=0, cpu_ms=0, handles=0, threads=0, tree_mib=0)
        return row

    def calibrate(self):
        while not self.session.observe(self.read("idle")):
            time.sleep(.1)
        self.log("baseline", values=dict(self.session.base))

    def measure(self, processes, active, total, peak_job):
        phase = phase_of(processes, active)
        for p in processes:
            key = p["identity"]
            self.max_private[key] = max(p["private_bytes"], self.max_private.get(key, 0))
        return self.check(phase, processes_seen=processes, active=active, started=total,
                          peak_job_bytes=peak_job, incomplete=len(processes) != active)

    def check(self, phase, **data):
        s = self.session
        row = self.read(phase, **data)
        # Validate host counters only. The Job Object enforces the separate
        # build-tree limits. Never report placeholder fields as child evidence.
        s.validator._check("baseline", dict(row, ms=0))
        for key, cap in (("win_pool_mib", 64), ("win_paged_mib", 64),
                         ("win_nonpaged_mib", 64), ("tcp_live", 4), ("time_wait", 8)):
            if row[key] > s.base[key] + cap:
                s.stop(key)
        if phase != self.phase:
            self.trends.transition(self.phase)
            if self.phase == "build":
                for k, sign in pressure_fields("windows").items():
                    if sign < 0:
                        tools = tuple(sorted(self.tools))
                        self.trends.push((("build_median", tools), k), -median_low(x[k] for x in self.build))
                        if not data.get("incomplete") and all(
                                p["image"].lower() in ("python.exe", "python3.exe")
                                for p in data.get("processes_seen", ())):
                            self.trends.push((("after_build", tools), k), -row[k])
                self.build.clear()
                self.tools.clear()
            self.phase = phase
        if phase == "build":
            self.build.append(row)
            self.tools.update(p["image"].lower() for p in data["processes_seen"]
                              if p["image"].lower() in TOOLS)
        self.trends.add(phase, row["ms"], row)
        return row

    def recover(self):
        start = quiet = time.monotonic()
        while True:
            row = self.check("recovery")
            now = time.monotonic()
            if now - start > 30:
                self.session.stop("recovery timeout")
            if recovery_problem(self.session.base, row):
                quiet = now
            elif now - quiet >= 5:
                self.log("recovered", sampled_peak_private_bytes=self.max_private)
                return
            time.sleep(.1)


def supervised(run, command, log_path):
    with Path(log_path).open("x", encoding="utf-8") as stream:
        monitor = BuildMonitor(stream)
        try:
            monitor.calibrate()
            status = run(command, measure=monitor.measure)
            monitor.recover()
            monitor.log("exit", status=status)
            return status
        except BaseException as exc:
            monitor.log("hold", reason=str(exc), sampled_peak_private_bytes=monitor.max_private)
            raise
