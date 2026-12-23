"""Offline L8.8 plan and telemetry validation. This module cannot launch a workload."""
import argparse
import json
from statistics import median_low
from types import MappingProxyType
from dataclasses import dataclass, asdict


@dataclass(frozen=True)
class Plan:
    stage: str
    rounds: int = 1
    payload: int = 1
    concurrent: int = 1
    deadline_ms: int = 500
    cooldown_ms: int = 5000

    def validate(self):
        ceilings = {"byte": (1, 1), "timeout": (1, 0), "cancel-accept": (1, 0),
                    "cancel-read": (1, 0), "close-wait": (1, 0),
                    "reuse": (4, 1), "flow": (1, 4096)}
        if self.stage not in ceilings:
            raise ValueError("unknown stage")
        rounds, payload = ceilings[self.stage]
        for key, low, high in (("rounds", 1, rounds), ("payload", int(payload > 0), payload),
                               ("concurrent", 1, 1), ("deadline_ms", 1, 500),
                               ("cooldown_ms", 5000, 30000)):
            value = getattr(self, key)
            if type(value) is not int or not low <= value <= high:
                raise ValueError(key)
        return self


class Hold(RuntimeError):
    pass


HEADROOM = 8192
IDLE_MS = 60000
MAX_GAP_MS = 250


def pressure_fields(host):
    fields = {"kernel_mib": 1, "available_mib": -1}
    if host != "macos":
        fields.update(win_pool_mib=1, win_paged_mib=1, win_nonpaged_mib=1,
                      win_available_mib=-1, win_commit_free_mib=-1)
    return fields


def recovery_problem(base, row):
    for key in ("kernel_mib", "win_pool_mib", "win_paged_mib", "win_nonpaged_mib"):
        if key in base and row[key] > base[key] + 16:
            return key
    for key in ("available_mib", "win_available_mib", "win_commit_free_mib"):
        if key in base and row[key] + 128 < base[key]:
            return key
    if row["tcp_live"] > base["tcp_live"]:
        return "tcp_live"
    return None


class Session:
    """One calibration per host session. A failed session cannot be rearmed."""
    def __init__(self, host):
        self.host = host
        self.validator = Monitor(None, host)
        self.idle = []
        self.ready = False
        self.quiet_since = None
        self.last_ms = None
        self.base = self.failure = self.current = None
        self.windows = []
        self.results = []
        self.trigger = None

    def stop(self, reason):
        self.failure = self.failure or str(reason)
        raise Hold(self.failure)

    def observe(self, row):
        if self.failure or self.ready or len(self.idle) >= 800:
            self.stop("invalid calibration")
        try:
            self.validator._check("baseline", dict(row, ms=0))
        except (Hold, TypeError, ValueError) as exc:
            self.stop(exc)
        ms = row.get("ms")
        if type(ms) is not int or (not self.idle and ms != 0) or (
                self.idle and not 0 < ms - self.last_ms <= MAX_GAP_MS):
            self.stop("idle sampling gap")
        self.last_ms = ms
        if self.base is not None:
            return self.quiet(row)
        self.idle.append(dict(row))
        if ms < IDLE_MS:
            return False
        base = {k: median_low(r[k] for r in self.idle) for k in row}
        base["ms"] = 0
        for key, sign in pressure_fields(self.host).items():
            # Consecutive five-second medians reject persistent drift while
            # ignoring single noisy samples. Never move the session baseline.
            values = [sign * median_low(r[key] for r in self.idle if r["ms"] // 5000 == i)
                      for i in range(12)]
            self.trend(key, values, 5000)
            if values[-1] - values[0] > (16 if sign > 0 else 128):
                self.stop("idle drift " + key)
            if sign > 0 and max(values) > base[key] + 64:
                self.stop("elevated idle window " + key)
        self.base = MappingProxyType(base)
        for reading in self.idle:
            self.quiet(reading)
        return self.ready

    def quiet(self, row):
        # No child exists yet. A transient resets the quiet interval only.
        # The median is fixed even if we have to wait for recovery.
        ms = row["ms"]
        if ms > IDLE_MS + 30000:
            self.stop("no quiet admission window")
        if recovery_problem(self.base, row):
            self.quiet_since = None
        elif self.quiet_since is None:
            self.quiet_since = ms
        self.ready = (ms >= IDLE_MS and self.quiet_since is not None
                      and ms - self.quiet_since >= 5000)
        return self.ready

    def trend(self, key, values, width=0, offset=0):
        threshold = 8 if pressure_fields(self.host)[key] > 0 else 64
        for i in range(3, len(values)):
            a, b, c, d = values[i-3:i+1]
            if a < b < c < d and d - a >= threshold:
                if width:
                    self.trigger = dict(key=key, first_ms=(offset + i - 3) * width,
                                        last_ms=(offset + i + 1) * width, width_ms=width,
                                        movement=d - a)
                self.stop("sustained growth " + key)

    def begin(self, plan=None):
        if self.failure or not self.ready or self.current is not None:
            self.stop("session not ready")
        self.current = Monitor(plan, self.host)
        row = {key: self.base.get(key, 0) for key in self.current.required}
        # Independent medians can differ from a single simultaneous observation.
        self.current._accept("baseline", row, calibrated=True)
        self.windows = []

    def sample(self, phase, row):
        if self.failure or self.current is None:
            self.stop("no active stage")
        try:
            self.current.sample(phase, row)
        except Hold as exc:
            self.stop(exc)
        bucket = row["ms"] // 1000
        if bucket == len(self.windows):
            self.windows.append([])
            for key, sign in pressure_fields(self.host).items():
                self.trend(key, [sign * median_low(r[key] for r in group)
                                 for group in self.windows[-5:-1]], 1000, max(0, bucket - 4))
        self.windows[-1].append(dict(row))

    def finish(self):
        if self.failure or self.current is None:
            self.stop("no completed stage")
        try:
            peak = self.current.finish()
        except Hold as exc:
            self.stop(exc)
        self.results.append(dict(self.current.last))
        for key, sign in pressure_fields(self.host).items():
            self.trend(key, [sign * r[key] for r in [self.base] + self.results[-4:]])
        self.current = None
        return peak


class Monitor:
    """Consume one stage in order. An alarm permanently invalidates this instance."""
    limits = dict(cpu_ms=2000, tree_mib=128, handles=256, threads=8, processes=1,
                  sockets=3, connections_per_second=1, close_errors=0, denied=0)
    resources = ("tree_mib", "handles", "threads", "processes", "sockets",
                 "pending", "watches", "leases", "charges", "allocations")
    required = set(limits) | set(resources) | {
        "ms", "available_mib", "kernel_mib", "ports_pct", "time_wait",
        "tcp_live", "connections", "traffic", "contained"}
    phases = {"start": ("baseline",), "baseline": ("run",), "run": ("run", "drain"),
              "drain": ("recover",), "recover": ("recover", "final"), "final": ()}

    def __init__(self, plan, host):
        # The fixed idle child has no Vo4 runtime or application traffic.
        self.plan = plan.validate() if plan is not None else None
        if host not in ("windows", "wsl", "macos"):
            raise ValueError("host")
        self.host = host
        self.required = set(self.required)
        if self.plan is None:
            self.resources = self.resources[:5]
            self.required -= {"pending", "watches", "leases", "charges", "allocations",
                              "close_errors", "connections_per_second", "denied", "traffic", "connections"}
        if host in ("windows", "wsl"):
            self.required.update(("win_available_mib", "win_commit_free_mib", "win_pool_mib",
                                  "win_commit_limit_mib", "win_committed_mib",
                                  "win_paged_mib", "win_nonpaged_mib"))
        self.phase = "start"
        self.peak = {}
        self.last = {}
        self.records = {}
        self.failure = None

    def finish(self):
        if self.phase != "final" or self.failure:
            self.failure = self.failure or "incomplete telemetry"
            raise Hold(self.failure)
        return dict(self.peak)

    def sample(self, phase, row):
        self._accept(phase, row)

    def _accept(self, phase, row, calibrated=False):
        if self.failure:
            raise Hold(self.failure)
        try:
            self._check(phase, row, calibrated)
        except Hold as error:
            self.failure = str(error)
            raise
        self.phase = phase
        self.last = dict(row)
        self.records[phase] = self.last
        for key, value in row.items():
            self.peak[key] = max(self.peak.get(key, 0), value)

    def _check(self, phase, row, calibrated=False):
        if phase not in self.phases[self.phase]:
            raise Hold("stage order")
        if (not isinstance(row, dict) or set(row) != self.required or
                any(type(v) is not int or v < 0 for v in row.values())):
            raise Hold("missing or invalid telemetry")
        if row["contained"] != 1 or row["available_mib"] < HEADROOM or row["ports_pct"] > 50:
            raise Hold("containment or headroom")
        if self.host != "macos" and min(row["win_available_mib"], row["win_commit_free_mib"]) < HEADROOM:
            raise Hold("Windows pressure")
        # The three measurements come from one sample and round down separately.
        # Per-field medians need not satisfy this identity when the limit changes.
        if self.host != "macos" and not calibrated and (
                row["win_commit_limit_mib"] - row["win_committed_mib"] -
                row["win_commit_free_mib"] not in (0, 1)):
            raise Hold("inconsistent commit counters")
        if self.host != "macos" and not calibrated and row["win_pool_mib"] - row["win_paged_mib"] - row["win_nonpaged_mib"] not in (0, 1):
            raise Hold("inconsistent pool counters")
        for key, cap in self.limits.items():
            if key in self.required and row[key] > cap:
                raise Hold(key)
        connections = int(self.plan is not None and self.plan.stage not in ("timeout", "cancel-accept"))
        if self.plan and (row["connections"] > connections or row["traffic"] > self.plan.payload):
            raise Hold("workload budget")
        if self.plan is None and row["sockets"]:
            raise Hold("unexpected child socket")
        if phase == "baseline":
            if row["ms"] or row.get("connections") or row.get("traffic"):
                raise Hold("dirty baseline")
        else:
            if not 0 < row["ms"] - self.last["ms"] <= MAX_GAP_MS:
                raise Hold("sampling gap")
            if any(row[k] < self.last[k] for k in ("connections", "traffic", "cpu_ms") if k in self.required):
                raise Hold("counter regression")
            base = self.records["baseline"]
            for key in ("win_pool_mib", "win_paged_mib", "win_nonpaged_mib"):
                if key in base and row[key] > base[key] + 64:
                    raise Hold(key)
            for key, delta in (("kernel_mib", 64), ("tcp_live", 4), ("time_wait", 8)):
                if row[key] > base[key] + delta:
                    raise Hold(key)
        if phase in ("run", "drain") and row["ms"] > 10000:
            raise Hold("wall time")
        if phase != "run" and any(row[k] for k in self.resources):
            raise Hold("outstanding resources")
        if self.plan and phase in ("drain", "recover", "final") and (
                row["connections"] != connections or row["traffic"] != self.plan.payload):
            raise Hold("incomplete workload")
        if phase in ("recover", "final"):
            elapsed = row["ms"] - self.records["drain"]["ms"]
            cooldown = self.plan.cooldown_ms if self.plan else 5000
            if elapsed > 30000 or (phase == "final" and elapsed < cooldown):
                raise Hold("recovery time")
            if phase == "final":
                problem = recovery_problem(base, row)
                if problem:
                    raise Hold("unrecovered host " + problem)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stage")
    for key, default in (("rounds", 1), ("payload", 1), ("concurrent", 1),
                         ("deadline-ms", 500), ("cooldown-ms", 5000)):
        parser.add_argument("--" + key, type=int, default=default)
    args = parser.parse_args()
    if args.stage is None:
        print("HOLD. No stage selected.")
        return
    try:
        plan = Plan(**vars(args)).validate()
    except ValueError as error:
        parser.error(str(error))
    print(json.dumps({"launch": False, "plan": asdict(plan), "limits": Monitor.limits}))


if __name__ == "__main__":
    main()
