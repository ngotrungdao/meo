"""Offline build monitor checks. Optional historical JSONL replay never launches a job."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import io
import json
import sys
import os
import unittest
from unittest.mock import patch

from tests.infrastructure import windows_build_monitor as guard
from tests.stdlib.network.tcp_attribution import owner_counts
from tests.stdlib.network.tcp_safety import Hold


def sample(loss=0, pool=0):
    return dict(available_mib=26000, kernel_mib=866 + pool, win_pool_mib=866 + pool,
                win_paged_mib=375 + pool, win_nonpaged_mib=491, win_available_mib=26000,
                win_commit_free_mib=27534 - loss, win_committed_mib=7183 + loss,
                win_commit_limit_mib=34717, ports_pct=1, sockets=0, time_wait=46, tcp_live=53)


def process(name, identity="1@1"):
    return dict(identity=identity, image=name, private_bytes=125)


class Tests(unittest.TestCase):
    def setUp(self):
        with patch.object(guard, "port_range", return_value=(49152, 65535)):
            self.m = guard.BuildMonitor(io.StringIO())
        self.m.session.base = sample()
        self.ms = 0

    def feed(self, row, names=(), ms=None):
        procs = [process(name, f"{i}@1") for i, name in enumerate(names)]
        with patch.object(guard, "sample", return_value=dict(row)), patch.object(
                guard.time, "monotonic_ns", return_value=(self.ms if ms is None else ms)*1000000):
            self.m.measure(procs, len(procs), 10, 100000)
        self.ms += 100

    def test_roles(self):
        self.assertEqual(guard.phase_of([process("Clang.exe")], 1), "build")
        self.assertEqual(guard.phase_of([process("clang.exe")], 2), "runtime")
        self.assertEqual(guard.phase_of([process("meo.exe"), process("main.exe")], 2), "runtime")

    def test_identity(self):
        for key in ("5@1", "5@2"):
            with patch.object(guard, "sample", return_value=sample()):
                self.m.measure([process("main.exe", key)], 1, 2, 1000)
        self.assertEqual(len(self.m.max_private), 2)

    def test_startup(self):
        for loss, name in zip((0, 25, 47, 70, 0), ("python", "clang", "clang", "clang", "python")):
            for _ in range(10):
                self.feed(sample(loss), [name + ".exe"])

    def test_runtime(self):
        with self.assertRaisesRegex(Hold, "sustained growth win_commit_free"):
            for i in range(41):
                self.feed(sample(22*(i//10)), ["main.exe"])

    def test_builds(self):
        with self.assertRaisesRegex(Hold, "sustained growth win_commit_free"):
            for loss in (0, 20, 40, 64):
                self.feed(sample(loss), ["clang.exe"])
                self.feed(sample(), ["python.exe"])

    def test_between_builds(self):
        with self.assertRaisesRegex(Hold, "sustained growth win_commit_free"):
            for loss in (0, 20, 40, 64):
                self.feed(sample(80), ["clang.exe"])
                self.feed(sample(loss), ["python.exe"])

    def test_pool_across_phases(self):
        with self.assertRaisesRegex(Hold, "sustained growth kernel"):
            for i in range(41):
                self.feed(sample(pool=3*(i//10)), ["main.exe" if i%2 else "clang.exe"])

    def test_cap(self):
        with self.assertRaisesRegex(Hold, "win_pool"):
            self.feed(sample(pool=65), ["clang.exe"])

    def test_gap(self):
        self.feed(sample())
        with self.assertRaisesRegex(Hold, "sampling gap"):
            self.feed(sample(), ["clang.exe"], 251)

    def test_unrecovered(self):
        with patch.object(self.m.background, "collect"), patch.object(
                guard.time, "monotonic", side_effect=[0, 1, 6, 31]), patch.object(
                guard.time, "sleep"), patch.object(guard, "sample", side_effect=lambda *_:sample(129)):
            with self.assertRaisesRegex(Hold, "recovery timeout"):
                self.m.recover()

    def test_unresolved_owner(self):
        snap = dict(before=12, owners={0: {"time_wait": 1}, 7: {"established": 2},
                                      9: {"listen": 1}, 10: {"syn_sent": 1}})
        result = owner_counts(snap, {"7@13": 1, "9@11": 2})
        self.assertEqual(result, {"0@unknown": {"time_wait": 1},
                                  "7@unknown": {"established": 2},
                                  "9@11": {"listen": 1}, "10@unknown": {"syn_sent": 1}})

    def test_background(self):
        def host(pid, ports, snapshot):
            snapshot.update(before=123, owners={7: {"established": self.count}})
            return dict(sample(), tcp_live=self.count, time_wait=0)

        def memory(images):
            images["7@11"] = "browser.exe"
            return {f"{os.getpid()}@1": 43, "7@11": self.count * 100}, 3

        with patch.object(guard, "sample", host), patch("tests.stdlib.network.tcp_attribution.private_commit", memory), \
                patch.object(guard.time, "monotonic_ns", return_value=1000000):
            self.count = 1
            self.m.read("idle")
            self.m.read("idle")
            self.count = 2
            self.m.read("idle")
            self.m.read("recovery")
        entries = [json.loads(line) for line in self.m.stream.getvalue().splitlines()]
        reports = [r for r in entries if r["stage"] == "attribution"]
        self.assertEqual([r["phase"] for r in reports], ["idle", "idle", "recovery"])
        self.assertEqual(reports[-1]["external"], {"7@11": 200})
        self.assertEqual(reports[-1]["change"]["matched_external_delta_bytes"], 100)
        self.assertEqual(reports[-1]["unavailable"], 3)
        self.assertEqual(reports[-1]["tcp_by_owner"]["7@11"], {"established": 2})
        self.assertEqual(reports[-1]["images"]["7@11"], "browser.exe")
        self.assertEqual(entries[-1]["tcp_live"], 2)

    def replay(self, path):
        # Historical process images were not captured. Treat every active
        # sample as runtime to avoid inferring compiler identities.
        with open(path) as stream:
            for line in stream:
                row = json.loads(line)
                ms = round(row.pop("t")*1000)
                count = row.pop("active")
                del row["total"]
                if count:
                    self.feed(row, ["unknown.exe"]*count, ms)
        print("PASS replay of active samples only, no cleanup evidence inferred")


if __name__ == "__main__":
    if len(sys.argv) == 2:
        test = Tests()
        test.setUp()
        test.replay(sys.argv[1])
    else:
        unittest.main()
