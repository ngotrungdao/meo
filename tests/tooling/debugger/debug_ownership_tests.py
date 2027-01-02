"""Compare release and weak lifetime with and without paused inspection."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from collections import defaultdict
import os
import re
import subprocess
import tempfile
import time
from statistics import median

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.tooling.debugger.debug_evaluate_tests import INITIALIZE, LEDGER, evaluate, expect_value, expect_rejected

NATIVE = LEDGER + r"""
static unsigned char tags[] = {1, 2};
static int64_t order;
static unsigned char *makeTag(int64_t n) { return tags + n - 1; }
static void dropTag(uint8_t *ptr) { order = order * 10 + *(unsigned char *)ptr; }
static int64_t releaseOrder(void) { return order; }
static int64_t transitions(void) { return events; }
"""

SOURCE = """module owner_probe;
import std.console { print };
extern "C" void checkpoint();
extern "C" void verifyPause();
extern "C" c_owned uint8 makeTag(int64 idValue);
extern "C" void dropTag(c_inout uint8 tagValue);
extern "C" int64 releaseOrder();
extern "C" int64 transitions();
exception Stop {}
class Leaf {
    int64 xValue;
    constructor(int64 xValue) { this.xValue = xValue; }
    void inspect(int64 argValue) {
        unsafe { checkpoint(); }
        int64 method = 0;
        unsafe { verifyPause(); }
    }
}
class Tree {
    embed Leaf leafChild;
    constructor() { this.leafChild = new Leaf(42); }
}
void main() {
    weak Leaf saved;
    weak Leaf emptyView;
    int64 balance = 41;
    try {
        unsafe {
            own NativeResource firstOwner = new NativeResource(makeTag(1), dropTag);
            own Tree tree = new Tree();
            weak Tree sourceView = &tree; own Tree otherOwner = new Tree.copy(sourceView) ?? new Tree();
            saved = &tree.leafChild;
            weak Leaf copyView = &otherOwner.leafChild;
            saved?.inspect(42);
            own NativeResource lastOwner = new NativeResource(makeTag(2), dropTag);
            balance = 42;
            int64 numberValue = transitions();
            checkpoint();
            int64 summaryValue = 1;
            int64 live = numberValue;
            verifyPause();
            tree.leafChild = new Leaf(0);
            checkpoint();
            int64 removed = live;
            verifyPause();
            print(saved == null && copyView != null && removed > 0);
            saved = copyView;
            throw Stop();
        }
    } catch (Stop errorValue) {
        unsafe { checkpoint(); }
        int64 done = 0;
        unsafe { verifyPause(); }
        print(saved == null);
    }
    unsafe {
        print(releaseOrder());
        print(transitions());
    }
}
"""


def extra_roots(kind):
    return "".join(f"    own {kind} padOwner{i} = new {kind}({i});\n"
                   f"    weak {kind} pad{i} = &padOwner{i};\n" for i in range(34))


SOURCE = SOURCE.replace("    weak Leaf emptyView;", "    weak Leaf emptyView;\n" + extra_roots("Leaf"))


def inspect(dap, frame, stage):
    # Watch and hover must work even before the first Variables request.
    if stage == "method":
        expect_value(dap, frame, "this?.xValue", "42", "int64", "watch")
    elif stage == "removed":
        expect_rejected(dap, frame, "saved?.xValue", "expired")
    scope = dap.response(dap.send("scopes", {"frameId": frame}))["body"]["scopes"][0]
    assert "objects" in scope.get("meoIsolate", ""), scope
    if stage == "summary":
        expect_value(dap, frame, "balance", "42", "int64")
        return None
    ref = scope["variablesReference"]
    values = dap.response(dap.send("variables", {"variablesReference": ref}))["body"]["variables"]
    locals_ = {v["name"]: v for v in values}
    assert locals_["[isolate]"]["value"] == scope["meoIsolate"]
    if stage != "method":
        for i in range(34):
            assert locals_[f"padOwner{i}"]["meoOwnership"] == "strong", locals_.keys()
            assert locals_[f"pad{i}"]["meoOwnership"] == "weak", locals_.keys()
        assert locals_["balance"]["value"] == "42", locals_.keys()
        expect_value(dap, frame, "balance", "42", "int64", "watch")
        expect_value(dap, frame, "pad0?.xValue", "0", "int64")
        expect_value(dap, frame, "pad33?.xValue", "33", "int64")
        counts = re.search(r"(\d+) objects, (\d+) weak controls", scope["meoIsolate"])
        assert counts and min(map(int, counts.groups())) > 32, scope
    if stage == "method":
        assert locals_["argValue"]["meoOwnership"] == "value", locals_
        expect_value(dap, frame, "this?.xValue", "42", "int64")
        expect_rejected(dap, frame, "this.xValue", "unavailable")
    elif stage == "live":
        for name, role in (("firstOwner", "native"), ("tree", "strong"),
                           ("saved", "weak")):
            assert locals_[name]["meoOwnership"] == role, locals_
        assert locals_["firstOwner"]["value"] == "<native resource>"
        expect_value(dap, frame, "emptyView?.xValue", "null", "null")
        expect_value(dap, frame, "saved?.xValue", "42", "int64", "watch")
        expect_value(dap, frame, "tree.leafChild?.xValue", "42", "int64")
        identities = set()
        for tree, weak in (("tree", "saved"), ("otherOwner", "copyView")):
            parent = re.search(r"#(\d+)", locals_[tree]["value"])[1]
            child = evaluate(dap, frame, tree + ".leafChild")["body"]
            assert child["meoOwnership"] == "embedded", child
            assert "parent #" + parent + ")" in child["result"], child
            child_id = re.search(r"#(\d+)", child["result"])[1]
            assert "#" + child_id + " (weak live" in locals_[weak]["value"], locals_
            identities.update((child_id, parent))
        assert len(identities) == 4
    else:
        assert locals_["saved"]["value"] == "<expired>", locals_
        expect_rejected(dap, frame, "saved?.xValue", "expired")
        if stage == "removed":
            expect_value(dap, frame, "copyView?.xValue", "42", "int64")
            expect_value(dap, frame, "tree.leafChild?.xValue", "0", "int64")
    return ref


class ProfileDap(Dap):
    """Measure complete client requests, including any internal LLDB queries."""
    def __init__(self, *args):
        self.stage = None
        self.active = {}
        self.costs = defaultdict(float)
        super().__init__(*args)

    def send(self, command, arguments=None):
        start = time.perf_counter()
        seq = super().send(command, arguments)
        if self.stage:
            key = (self.stage, command, (arguments or {}).get("expression", ""))
            self.active[seq] = key, start
        return seq

    def response(self, sequence, timeout=30):
        result = super().response(sequence, timeout)
        if sequence in self.active:
            key, start = self.active.pop(sequence)
            self.costs[key] += (time.perf_counter() - start) * 1000
        return result


def run(compiler, project, source, observe, *, compare=False, current=True):
    os.environ["MEO_DEBUG_RAW_C"] = "0"
    os.environ["MEO_DEBUG_OWNERSHIP"] = str(int(observe))
    os.environ["MEO_DEBUG_OWNERSHIP_PROFILE"] = "1"
    timings = []
    dap = ProfileDap([str(compiler), "debug", "--dap"], project, project.parent / "owner.log")
    try:
        dap.response(dap.send("initialize", INITIALIZE))
        launch = dap.send("launch", {"program": str(source), "cwd": str(project)})
        dap.event("initialized", timeout=120)
        stages = ("method", "summary", "live", "removed", "done")
        lines = [next(i for i, line in enumerate(SOURCE.splitlines(), 1)
                      if "int64 " + ("summaryValue" if stage == "summary" else stage) + " =" in line) for stage in stages]
        points = dap.response(dap.send("setBreakpoints", {
            "source": {"path": str(source)}, "breakpoints": [{"line": line} for line in lines]
        }))["body"]["breakpoints"]
        assert len(points) == len(stages) and all(p["verified"] for p in points), points
        dap.response(dap.send("configurationDone", {}))
        dap.response(launch)
        previous = None
        for stage, line in zip(stages, lines):
            thread = dap.event("stopped")["body"]["threadId"]
            dap.stage = stage if observe else None
            start = time.perf_counter()
            top = dap.response(dap.send("stackTrace", {"threadId": thread}))["body"]["stackFrames"][0]
            stack = time.perf_counter() - start
            assert top["line"] == line, top
            dap.stage = None
            if previous:
                assert not dap.response(dap.send("variables", {"variablesReference": previous}))["success"]
            if not observe and stage == "method":
                expect_rejected(dap, top["id"], "this?.xValue", "unavailable")
            if observe:
                dap.stage = stage
                before = time.perf_counter()
                previous = inspect(dap, top["id"], stage)
                timings.append((stack * 1000, (time.perf_counter()-before)*1000))
            dap.stage = None
            dap.response(dap.send("continue", {"threadId": thread}))
        assert dap.event("exited")["body"]["exitCode"] == 0
        text = "".join(m["body"]["output"] for m in dap.pending if m.get("event") == "output")
        assert dap.response(dap.send("disconnect", {}))["success"]
        assert dap.process.wait(timeout=30) == 0
        match = re.search(r"true\s+true\s+21\s+(\d+)", text)
        assert match, text
        profile = (project.parent / "owner.log").read_text(encoding="utf8", errors="replace")
        rows = re.findall(r"ownership (\w+) reads=(\d+) bytes=(\d+) records=(\d+) hits=(\d+) cache=(\d+)", profile)
        if observe:
            assert [r[0] for r in rows] == [
                "stackTrace", "evaluate", "stackTrace", "stackTrace", "variables",
                "stackTrace", "evaluate", "stackTrace", "variables"], profile
            for command, reads, size, records, hits, cache in rows:
                if command == "stackTrace":
                    assert (reads, size, records, cache) == ("1", "1568", "0", "0"), rows
                else:
                    assert int(records) > 64 and 0 < int(cache) <= 16384, rows
                    assert int(reads) + int(hits) >= int(records), rows
            counts = [(int(n), int(m)) for n, m in
                      re.findall(r"locals native=(\d+) mapped=(\d+)", profile)]
            if current:
                # One method frame, then three frames with all 34 strong/weak pairs.
                # A cleanup slot per root (or per declaration) would exceed this
                # allowance for LLDB and platform-specific implementation locals.
                assert len(counts) == 4, counts
                for native, mapped in counts[1:]:
                    assert 68 <= mapped <= native < mapped + 34, counts
            if not compare:
                print("ownership profile", rows)
            print(f"native/mapped locals {counts}, reads {sum(int(row[1]) for row in rows)}, "
                  f"requested {sum(int(row[2]) for row in rows)} bytes")
            stack, inspection = zip(*timings)
            dap.costs["total Variables"] = sum(cost for key, cost in dap.costs.items()
                                               if key[1] == "variables")
            dap.costs["total stack"] = sum(stack)
            dap.costs["total inspection"] = sum(inspection)
            dap.costs["combined"] = sum(stack) + sum(inspection)
        else:
            assert not rows and "locals native=" not in profile, profile
        return int(match[1]), dap.costs
    except Exception:
        print((project.parent / "owner.log").read_text(encoding="utf8", errors="replace")[-1400:])
        raise
    finally:
        dap.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    parser.add_argument("--compare", type=Path, help="13.11B compiler for matched timing runs")
    parser.add_argument("--timings", action="store_true", help="Report each client request")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    with tempfile.TemporaryDirectory(prefix="meo-evaluate-") as directory:
        work = Path(directory)
        result = subprocess.run([str(compiler), "create", "cli", "owner_probe"],
                                cwd=work, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr)
        project = work / "owner_probe"
        source = project / "src" / "owner_probe" / "main.meo"
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[native]\nsource="ledger.h"\n')
        (project / "ledger.h").write_text(NATIVE, encoding="utf-8")
        source.write_text(SOURCE, encoding="utf-8")
        baseline, _ = run(compiler, project, source, False)
        versions = {"current": compiler}
        if args.compare:
            versions = {"before": args.compare.resolve(), **versions}
        samples = defaultdict(list)
        for iteration in range(3 if args.compare else 1):
            for label in reversed(versions) if iteration % 2 else versions:
                observed, costs = run(versions[label], project, source, True,
                                      compare=bool(args.compare), current=label == "current")
                assert baseline == observed and observed > 0, (baseline, observed)
                samples[label].append(costs)
                print(f"{label} combined {costs['combined']:.3f}ms")
        print("Median client time in ms:", *versions)
        for key in costs:
            if isinstance(key, tuple) and not args.timings:
                continue
            print(key, *(round(median(row[key] for row in samples[v]), 3) for v in versions))
        print(f"PASS ownership, weak this, expiry, copy, release order 21, {observed} allocator events, final 0")


if __name__ == "__main__":
    main()
