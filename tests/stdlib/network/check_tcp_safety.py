"""Synthetic readings only. No host sampling or subprocesses."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

from tests.stdlib.network.tcp_safety import Hold, Monitor, Plan, Session
from tests.stdlib.network.check_tcp_guard import Watchdog
from tests.stdlib.network.tcp_attribution import MIB, partition, compare, classification, interval_change
from tests.stdlib.network.tcp_stage_source import source


def expect_stop(action, error=Hold):
    try:
        action()
    except error:
        return
    raise AssertionError("unsafe input accepted")


def check(host):
    plan = Plan("byte")
    m = Monitor(plan, host)
    base = {key: 0 for key in m.required}
    base.update(contained=1, available_mib=8192, time_wait=12, tcp_live=4)
    if host != "macos":
        base.update(win_available_mib=8192, win_commit_free_mib=8192,
                    win_commit_limit_mib=12288, win_committed_mib=4096)
    run = dict(base, ms=250, handles=12, processes=1, connections=1, traffic=1, sockets=3)
    drain = dict(base, ms=500, connections=1, traffic=1, time_wait=13)
    m.sample("baseline", base)
    m.sample("run", run)
    m.sample("drain", drain)
    for ms in range(750, 5501, 250):
        m.sample("final" if ms == 5500 else "recover", dict(drain, ms=ms))
    assert m.finish()["sockets"] == 3 and m.peak["time_wait"] == 13
    faults = [dict(ms=251), dict(cpu_ms=2001), dict(handles=257), dict(denied=1),
              dict(contained=0), dict(available_mib=4095), dict(traffic=2),
              dict(ports_pct=51), dict(kernel_mib=65), dict(close_errors=1)]
    if host != "macos":
        faults.extend([dict(win_commit_free_mib=4095), dict(win_committed_mib=4200)])
    for fault in faults:
        m = Monitor(plan, host)
        m.sample("baseline", base)
        expect_stop(lambda: m.sample("run", dict(run, **fault)))
        expect_stop(lambda: m.sample("run", run))
    for resource in Monitor.resources:
        m = Monitor(plan, host)
        m.sample("baseline", base)
        m.sample("run", run)
        expect_stop(lambda: m.sample("drain", dict(drain, **{resource: 1})))
    m = Monitor(plan, host)
    expect_stop(lambda: m.sample("baseline", {}))
    m = Monitor(plan, host)
    m.sample("baseline", base)
    expect_stop(m.finish)
    m = Monitor(plan, host)
    m.sample("baseline", base)
    for ms in range(250, 10001, 250):
        m.sample("run", dict(run, ms=ms))
    expect_stop(lambda: m.sample("run", dict(run, ms=10250)))
    adaptive(host, base)


def adaptive(host, base):
    def idle(ms, **values):
        row = dict(base, ms=ms)
        for key in ("connections", "traffic", "leases", "watches", "pending", "charges",
                    "allocations", "denied", "close_errors", "connections_per_second"):
            del row[key]
        row.update(values)
        return row

    for fault in ({"available_mib": 8191}, {"contained": 0}, {"sockets": 1}):
        s = Session(host)
        expect_stop(lambda: s.observe(idle(0, **fault)))
        expect_stop(lambda: s.begin())
    s = Session(host)
    s.observe(idle(0))
    expect_stop(lambda: s.observe(idle(251)))
    if host != "macos":
        s = Session(host)
        expect_stop(lambda: s.observe(idle(0, win_pool_mib=42)))
    s = Session(host)
    for ms in range(0, 60000, 250):
        assert not s.observe(idle(ms, kernel_mib=ms // 5000 * 3))
    expect_stop(lambda: s.observe(idle(60000, kernel_mib=36)))
    s = Session(host)
    for ms in range(0, 60000, 250):
        s.observe(idle(ms, kernel_mib=65 if 5000 <= ms < 10000 else 0))
    expect_stop(lambda: s.observe(idle(60000)))
    s = Session(host)
    for ms in range(0, 65000, 250):
        assert not s.observe(idle(ms, kernel_mib=65 if ms == 59750 else 0))
    assert s.observe(idle(65000)) and s.base["kernel_mib"] == 0
    s.begin()
    expect_stop(lambda: s.sample("run", idle(250, kernel_mib=65)))
    s = Session(host)
    for ms in range(0, 60000, 250):
        assert not s.observe(idle(ms, kernel_mib=10 if ms == 0 else 0))
    assert s.observe(idle(60000)) and s.base["kernel_mib"] == 0
    for growth in (2, 4, 6, 17):
        s.begin()
        assert s.current.records["baseline"]["kernel_mib"] == 0
        s.sample("run", idle(250, processes=1))
        s.sample("drain", idle(500))
        for ms in range(750, 5500, 250):
            s.sample("recover", idle(ms, kernel_mib=growth))
        if growth > 16:
            expect_stop(lambda: s.sample("final", idle(5500, kernel_mib=growth)))
            expect_stop(lambda: s.begin())
        else:
            s.sample("final", idle(5500, kernel_mib=growth))
            s.finish()
    s = Session(host)
    expect_stop(lambda: s.trend("kernel_mib", [0, 3, 6, 9]))


def watchdog_control():
    class Child:
        killed = False

        def poll(self):
            return None

        def kill(self):
            self.killed = True

    class Tree:
        child = Child()

    watch = Watchdog(Tree())
    watch.deadline = 0
    watch.worker.start()
    watch.worker.join(1)
    expect_stop(watch.stop)
    assert Tree.child.killed


def check_attribution():
    own, job, outside = partition({"1@5": 70, "2@7": 60, "3@8": 90}, 1, 2)
    assert (own, job, outside) == (70, 60, {"3@8": 90})
    expect_stop(lambda: partition({"1@5": 70}, 1, 2))
    expect_stop(lambda: partition({}, 1, None))
    before = dict(limit=33000, committed=5000, supervisor=70, unavailable=2,
                  external={"3@8": 90, "4@9": MIB})
    after = dict(before, committed=5071, supervisor=80,
                 external={"3@8": 90 + 52*MIB, "4@11": 500*MIB})
    change = compare(before, after)
    assert change["matched_external_delta_bytes"] == 52*MIB
    assert change["appeared"] == change["disappeared"] == 1
    assert change["supervisor_delta_bytes"] == 10
    assert classification("commit", True, change) == "outstanding test resources"
    assert classification("commit", False, change) == "external growth observed"
    assert classification("commit", False, None) == "inconclusive"
    limited = compare(before, dict(before, limit=32000))
    assert classification("commit", False, limited) == "system commit limit fell"
    trigger = dict(first_ms=30000, last_ms=50000, width_ms=5000)
    observations = [(0, after), (31000, before), (45500, after), (51000, before)]
    assert interval_change(observations, trigger)["committed_delta_mib"] == 71
    assert interval_change(observations[:2], trigger) is None


def check_byte_source():
    plan = Plan("byte")
    assert (plan.rounds, plan.concurrent, plan.payload) == (1, 1, 1)
    assert (plan.deadline_ms, plan.cooldown_ms) == (500, 5000)
    text = source(plan)
    calls = ['net.listen("127.0.0.1", 0)', 'net.connectAsync("127.0.0.1", server.localPort(), 500)',
             'server.acceptAsync(500)', 'server.close()', 'new NativeBuffer(1)',
             'dataOwner[1 - 1] = 71', 'client.writeAsync(dataOwner, 0, 1, 500)',
             'dataOwner[1 - 1] = 0', 'peerOwner.readAsync(dataOwner, used, 1 - used, 500)',
             'dataOwner[1 - 1] != 71', 'client.close()', 'peerOwner.close()', 'print("done")']
    assert all(text.count(call) == 1 for call in calls)
    positions = [text.index(call) for call in calls]
    assert positions == sorted(positions)
    assert text.count(".close()") == 3


if __name__ == "__main__":
    check_byte_source()
    check_attribution()
    watchdog_control()
    for host in ("windows", "wsl", "macos"):
        check(host)
    for plan in (Plan("unknown"), Plan("reuse", rounds=5), Plan("flow", payload=4097),
                 Plan("byte", concurrent=2), Plan("byte", cooldown_ms=1), Plan("byte", deadline_ms=501)):
        expect_stop(plan.validate, ValueError)
    expect_stop(lambda: source(Plan("close-wait", payload=0)), ValueError)
    for stage in ("byte", "reuse", "flow", "cancel-accept", "cancel-read", "timeout"):
        text = source(Plan(stage, payload=int(stage in ("byte", "reuse", "flow"))))
        assert "DEADLINE" not in text and "SIZE" not in text
        assert text.count("net.listen(") == 1 and text.count("net.connectAsync(") <= 1
    print("PASS synthetic TCP budgets, sticky alarms, recovery and missing telemetry")
