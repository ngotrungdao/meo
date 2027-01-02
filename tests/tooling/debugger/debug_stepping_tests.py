#!/usr/bin/env python3
"""Milestone 6: Meo-level stepping policy through the headless DAP path."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import subprocess
import tempfile
import time

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.tooling.debugger.debug_evaluate_tests import expect_value


ROOT = TESTS.parent
FIXTURE = ROOT / "tests" / "tooling/debugger/debugger" / "m3_matrix.meo"
FIXTURE_REMAINING = ROOT / "tests" / "tooling/debugger/debugger" / "m6_remaining_matrix.meo"
INITIALIZE = {
    "clientID": "meo-stepping-probe", "adapterID": "lldb",
    "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
    "supportsConfigurationDoneRequest": True,
}


class StepSession:
    def __init__(self, compiler, project, source, breakpoint):
        self.compiler = compiler
        self.source = source
        self.project = project
        log = project.parent / f"step-{breakpoint}.stderr.log"
        self.dap = Dap([str(compiler), "debug", "--dap"], source.parent, log)
        try:
            self._initialize(breakpoint)
        except BaseException:
            self.dap.close()
            raise

    def _initialize(self, breakpoint):
        reply = self.dap.response(self.dap.send("initialize", INITIALIZE))
        if not reply.get("success"):
            raise RuntimeError("initialize failed")
        for feature in ("supportsConditionalBreakpoints", "supportsHitConditionalBreakpoints",
                        "supportsLogPoints"):
            assert reply["body"].get(feature) is False, reply
        self.launch = self.dap.send("launch", {})
        self.dap.event("initialized", timeout=120)
        reply = self.dap.response(self.dap.send("setBreakpoints", {
            "source": {"path": str(self.source.resolve())},
            "breakpoints": [{"line": breakpoint}],
        }))
        points = reply.get("body", {}).get("breakpoints", [])
        if not points or not points[0].get("verified"):
            raise RuntimeError(f"breakpoint line {breakpoint} was not verified")
        self.dap.response(self.dap.send("configurationDone", {}))
        self.dap.response(self.launch, timeout=120)
        stopped = self.dap.event("stopped", timeout=120)
        self.thread = stopped["body"]["threadId"]
        self.frames = self.top()

    def top(self):
        frames = self.dap.response(self.dap.send("stackTrace", {
            "threadId": self.thread, "startFrame": 0, "levels": 8,
        }))["body"]["stackFrames"]
        return frames

    def step(self, command):
        request = self.dap.send(command, {"threadId": self.thread})
        self.dap.response(request, timeout=120)
        stopped = self.dap.event("stopped", timeout=120)
        self.last_reason = stopped["body"].get("reason")
        self.frames = self.top()
        return [(frame.get("name"), frame.get("line")) for frame in self.frames]

    def close(self):
        self.dap.close()


def expect(actual, expected, label):
    if actual != expected:
        raise RuntimeError(f"{label}: expected {expected!r}, got {actual!r}")


MAIN = """module routes;
import std.console { print };
alias Transform = int64 Function(int64);
void main() {
    try {
        relay();
    } catch (Bad outerValue) {
        print(outerValue.codeValue);
    } finally {
        print(20);
    }
    int64 iValue = 0;
    rounds: while (iValue < 3) {
        iValue = iValue + 1;
        try {
            switch (iValue) {
                case 1:
                    continue rounds;
                case 2:
                    print(22);
                default:
                    print(33);
            }
            while (true) {
                break;
            }
            if (iValue == 3) {
                break rounds;
            }
        } finally {
            print(iValue);
        }
    }
    int64 offsetValue = 40;
    own Transform callbackOwner = (int64 nValue) {
        int64 sumValue = offsetValue + nValue;
        return sumValue;
    };
    int64 answerValue = callbackOwner(2);
    print(answerValue);
    print(50); print(51);
}
"""
RELAY = """module routes;
import std.console { print };
void relay() {
    try {
        raiseBad();
    } catch (Bad innerValue) {
        print(11);
        rethrow;
    }
}
"""
LEAF = """module routes;
exception Bad { int64 codeValue; }
void raiseBad() {
    throw Bad(12);
}
"""


def labeled_iteration(compiler, work):
    subprocess.run([compiler, "create", "cli", "jumps"], cwd=work, check=True)
    project = work / "jumps"
    source = project / "src/jumps/main.meo"
    source.write_text("""module jumps;
import std.console { print };
void main() {
    own List<int64> items = new List<int64>();
    items.add(1);
    items.add(2);
    passes: for (int64 itemValue in items) {
        while (true) {
            try {
                if (itemValue == 1) {
                    continue passes;
                }
                break passes;
            } finally {
                print(itemValue);
            }
        }
    }
    print(3);
}
""", encoding="utf8")
    normal = subprocess.run([compiler, "run"], cwd=project, capture_output=True,
                            text=True, check=True)
    expect(normal.stdout.splitlines(), ["1", "2", "3"], "iteration trace")
    session = StepSession(compiler, project, source, 11)
    dap = session.dap
    try:
        expect(session.frames[0]["line"], 11, "continue breakpoint")
        for line in (15, 7, 8, 9, 10, 13, 15, 19):
            expect(session.step("next")[0], ("jumps.main", line), "labeled for-in")
            expect(session.last_reason, "step", "labeled step reason")
        dap.response(dap.send("continue", {"threadId": session.thread}))
        expect(dap.event("exited")["body"]["exitCode"], 0, "labeled exit")
        output = "".join(m["body"]["output"] for m in dap.history if m.get("event") == "output"
                         and m["body"].get("category") == "stdout")
        expect(output.splitlines(), normal.stdout.splitlines(), "labeled cleanup")
        dap.response(dap.send("disconnect", {}))
        expect(dap.process.wait(timeout=30), 0, "adapter shutdown")
    finally:
        session.close()
    print("PASS labeled for-in stepping, finalizers, output and disconnect")


def routes(compiler, work):
    subprocess.run([compiler, "create", "cli", "routes"], cwd=work, check=True)
    project = work / "routes"
    source = project / "src/routes/main.meo"
    relay = source.with_name("relay.meo")
    leaf = source.with_name("leaf.meo")
    for file, content in [(source, MAIN), (relay, RELAY), (leaf, LEAF)]:
        file.write_bytes(content.encode())
    run = subprocess.run([compiler, "run"], cwd=project, capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    expect(run.stdout.splitlines(), ["11", "12", "20", "1", "22", "2", "33", "3", "42", "50", "51"],
           "uninterrupted cleanup, switch and callback")
    session = StepSession(compiler, project, leaf, 4)
    dap = session.dap
    try:
        def points(file, *rows):
            return dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(file)}, "breakpoints": list(rows)}))

        def stop(command, file, line):
            name, actual = session.step(command)[0]
            expect((Path(session.frames[0]["source"]["path"]).name, actual),
                   (file.name, line), command + " " + name)

        installed = points(source, {"line": 12}, {"line": 39})
        assert installed["success"], installed
        call_point = installed["body"]["breakpoints"][1]
        for field in ("condition", "hitCondition", "logMessage"):
            rejected = points(source, {"line": 12, field: "2"})
            assert not rejected["success"] and "logpoints" in rejected["message"], rejected
        ambiguous = points(source, {"line": 41})
        assert not ambiguous["success"] and "Multiple statements" in ambiguous["message"], ambiguous
        stop("next", relay, 7)
        stop("next", relay, 8)
        stop("stepIn", source, 8)
        stop("next", source, 10)
        stop("continue", source, 12)
        expect(session.last_reason, "breakpoint", "outer user point restored")
        for line in (13, 14, 15, 16, 18, 31):
            stop("next", source, line)
        for line in (13, 14, 15, 16, 20, 16, 24, 25, 27, 31,
                     13, 14, 15, 16, 22, 16, 24, 25, 27, 28, 31, 34, 35, 39):
            stop("next", source, line)
        # Apple LLDB can finish "next" just before reaching the installed
        # call-site breakpoint on the same source line. Honor that specific
        # breakpoint once, then require the same closure entry on every host.
        prior = session.last_reason
        session.step("stepIn")
        if prior == "step" and session.last_reason == "breakpoint" and session.frames[0]["line"] == 39:
            event = next(m for m in reversed(dap.history) if m.get("event") == "stopped")
            assert call_point["id"] in event["body"]["hitBreakpointIds"], event
            expect(session.frames[0]["name"], "routes.main", "callback breakpoint")
            session.step("stepIn")
        expect((Path(session.frames[0]["source"]["path"]).name, session.frames[0]["line"]),
               (source.name, 36), "callback stepIn")
        assert "closure" in session.frames[0]["name"]
        expect_value(dap, session.frames[0]["id"], "offsetValue", "40", "int64")
        stop("next", source, 37)
        expect_value(dap, session.frames[0]["id"], "sumValue", "42", "int64")
        stop("stepOut", source, 40)
        source.write_bytes(MAIN.replace("40;", "41;").encode())
        stale = session.top()[0]
        assert not stale.get("source") and stale["line"] == 0 and "changed" in stale["name"], stale
        assert not points(source, {"line": 12})["success"]
        source.write_bytes(MAIN.encode())
        dap.response(dap.send("continue", {"threadId": session.thread}))
        expect(dap.event("exited")["body"]["exitCode"], 0, "debug exit")
        output = "".join(m["body"]["output"] for m in dap.history if m.get("event") == "output"
                         and m["body"].get("category") == "stdout")
        expect(output.splitlines(), run.stdout.splitlines(), "debug versus uninterrupted output")
    finally:
        session.close()
    # Neither user destructors nor custom operator declarations exist in V1.
    for invalid in ("while (true) { break outer; }",
                    "while (true) { continue outer; }"):
        source.write_text("module routes;\nvoid main() { " + invalid + " }\n", encoding="utf8")
        check = subprocess.run([compiler, "check"], cwd=project, capture_output=True)
        assert check.returncode and b"main.meo" in check.stderr + check.stdout, check
    for invalid in ("class Item { destructor() {} }",
                    "int64 operator +(int64 xValue, int64 yValue) { return xValue; }"):
        source.write_text(MAIN + invalid + "\n", encoding="utf8")
        check = subprocess.run([compiler, "check"], cwd=project, capture_output=True)
        assert check.returncode and b"main.meo" in check.stderr + check.stdout, check
    source.write_bytes(MAIN.encode())
    print("PASS cross-file handlers, user points, source freshness, loop cleanup and callback")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    temp = tempfile.TemporaryDirectory(prefix="meo-m6-step-")
    work = Path(temp.name)
    try:
        labeled_iteration(compiler, work)
        routes(compiler, work)
        source_text = FIXTURE.read_text(encoding="utf-8").replace(
            "module m3_matrix;", "module m6_matrix;", 1)
        result = subprocess.run([str(compiler), "create", "cli", "m6_matrix"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr.decode("utf-8", "replace"))
        project = work / "m6_matrix"
        source = project / "src" / "m6_matrix" / "main.meo"
        source.write_text(source_text, encoding="utf-8")

        def session(breakpoint):
            return StepSession(compiler, project, source, breakpoint)

        # Step over must skip generated validation/cleanup and show one source
        # statement at a time across calls, switch, try/finally, loops and a closure.
        session_ = session(67)
        try:
            expect([(f.get("name"), f.get("line")) for f in session_.frames],
                   [("m6_matrix.main", 67)], "main entry")
            lines = []
            for _ in range(8):
                lines.append(session_.step("next")[0][1])
            expect(lines, [68, 69, 70, 71, 72, 73, 74, 75], "main step-over")
            expect([f.get("name") for f in session_.frames][0], "m6_matrix.main", "frame name")
        finally:
            session_.close()

        # Step into a method, then out to the caller's next source statement.
        session_ = session(68)
        try:
            stepped = session_.step("stepIn")
            expect(stepped[0], ("m6_matrix.Counter.bump", 11), "method step-in")
            stepped = session_.step("stepOut")
            expect(stepped[0], ("m6_matrix.main", 69), "method step-out")
        finally:
            session_.close()

        # Constructors are user code and valid step-in targets.
        session_ = session(67)
        try:
            expect(session_.step("stepIn")[0],
                   ("m6_matrix.Counter.constructor", 8), "constructor step-in")
            expect(session_.step("stepOut")[0],
                   ("m6_matrix.main", 68), "constructor step-out")
        finally:
            session_.close()

        # Generic specialization identity in a stepped frame.
        session_ = session(69)
        try:
            stepped = session_.step("stepIn")
            expect(stepped[0], ("m6_matrix.identity<int64>", 17), "generic step-in")
        finally:
            session_.close()

        # Switch: follow the selected default arm, not generated dispatch.
        session_ = session(70)
        try:
            lines = [session_.step("stepIn")[0][1]]
            for _ in range(4):
                lines.append(session_.step("next")[0][1])
            expect(lines, [26, 27, 35, 36, 38], "switch step path")
        finally:
            session_.close()

        # try/catch/finally path and return to the caller.
        session_ = session(71)
        try:
            lines = [session_.step("stepIn")[0][1]]
            for _ in range(5):
                lines.append(session_.step("next")[0][1])
            expect(lines, [42, 43, 44, 47, 51, 53], "try/finally step path")
            stepped = session_.step("next")
            expect(stepped[0], ("m6_matrix.main", 71), "return from try/finally")
        finally:
            session_.close()

        # Loop: repeated source lines are valid stops on later iterations.
        session_ = session(72)
        try:
            lines = [session_.step("stepIn")[0][1]]
            for _ in range(7):
                lines.append(session_.step("next")[0][1])
            expect(lines, [57, 58, 59, 60, 61, 59, 60, 61], "while step path")
        finally:
            session_.close()

        # Closure body is user code and remains a valid step-in target.
        session_ = session(74)
        try:
            stepped = session_.step("stepIn")
            expect(stepped[0][1], 73, "closure step-in line")
            if "closure" not in stepped[0][0]:
                raise RuntimeError("closure step-in did not enter a closure frame: " +
                                   repr(stepped[0]))
        finally:
            session_.close()

        # Remaining matrix: short-circuit, for-in and interface dispatch.
        result = subprocess.run([str(compiler), "create", "cli", "m6_remaining"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create remaining matrix failed: " +
                               result.stderr.decode("utf-8", "replace"))
        remaining_project = work / "m6_remaining"
        remaining_source = (remaining_project / "src" / "m6_remaining" / "main.meo")
        remaining_source.write_text(FIXTURE_REMAINING.read_text(encoding="utf-8"),
                                    encoding="utf-8")

        def remaining(breakpoint):
            return StepSession(compiler, remaining_project, remaining_source, breakpoint)

        session_ = remaining(90)
        try:
            stepped = session_.step("stepIn")
            expect(stepped[0], ("m6_remaining.shortCircuit", 22), "short-circuit step-in")
            lines = []
            for _ in range(4):
                lines.append(session_.step("next")[0][1])
            expect(lines, [23, 24, 28, 31], "short-circuit step path")
        finally:
            session_.close()

        session_ = remaining(91)
        try:
            lines = [session_.step("stepIn")[0][1]]
            for _ in range(10):
                result_lines = session_.step("next")
                lines.append(result_lines[0][1])
            expect(lines, [35, 36, 37, 38, 39, 40, 39, 40, 39, 42, 91],
                   "for-in step path")
        finally:
            session_.close()

        session_ = remaining(94)
        try:
            expect(session_.step("stepIn")[0], ("m6_remaining.dispatch", 83),
                   "interface dispatch call step-in")
            expect(session_.step("next")[0], ("m6_remaining.dispatch", 84),
                   "interface dispatch next")
            expect(session_.step("next")[0], ("m6_remaining.dispatch", 85),
                   "interface dispatch call line")
            expect(session_.step("stepIn")[0], ("m6_remaining.talk", 79),
                   "interface-typed call step-in")
            expect(session_.step("stepIn")[0], ("m6_remaining.Plain.speak", 13),
                   "interface implementation step-in")
            expect(session_.step("stepOut")[0][0], "m6_remaining.dispatch",
                   "interface implementation step-out frame")
        finally:
            session_.close()

        # Breakpoints entered directly in catch handlers still step through
        # finally/return cleanup without stopping on generated bookkeeping.
        session_ = remaining(53)
        try:
            lines = [(session_.frames[0].get("name"), session_.frames[0].get("line"))]
            for _ in range(3):
                lines.append(session_.step("next")[0])
            expect(lines, [("m6_remaining.catches", 53),
                           ("m6_remaining.catches", 55),
                           ("m6_remaining.catches", 57),
                           ("m6_remaining.main", 92)], "catch/finally step path")
        finally:
            session_.close()

        session_ = remaining(73)
        try:
            lines = [("m6_remaining.rethrows", 73)]
            for _ in range(3):
                lines.append(session_.step("next")[0])
            expect(lines, [("m6_remaining.rethrows", 73),
                           ("m6_remaining.rethrows", 75),
                           ("m6_remaining.main", 93),
                           ("m6_remaining.main", 94)], "outer catch step path")
        finally:
            session_.close()

        # Step directly over throw and rethrow; temporary handler breakpoints
        # must deliver a normal step stop and be removed before further steps.
        session_ = remaining(92)
        try:
            lines = [session_.step("stepIn")[0][1]]
            for _ in range(6):
                stepped = session_.step("next")
                if session_.last_reason != "step":
                    raise RuntimeError("throw step did not resume as a step stop: " +
                                       str(session_.last_reason))
                lines.append(stepped[0][1])
            expect(lines, [46, 47, 48, 49, 53, 55, 57], "direct throw step path")
        finally:
            session_.close()

        original = FIXTURE_REMAINING.read_text(encoding="utf-8")
        for condition in ("if (nValue < 0) { // might throw",
                          'if ("throw" == "throw") {', "if (throwValue < 0) {"):
            variant = original.splitlines(keepends=True)
            if "throwValue" in condition:
                variant[44] = variant[44].replace("nValue", "throwValue")
                variant[48] = variant[48].replace("nValue", "throwValue")
            variant[47] = "        " + condition + "\n"
            remaining_source.write_text("".join(variant), encoding="utf-8")
            session_ = remaining(92)
            try:
                dap = session_.dap
                reply = dap.response(dap.send("setBreakpoints", {
                    "source": {"path": str(remaining_source.resolve())},
                    "breakpoints": [{"line": 93}],
                }))
                expect(reply["body"]["breakpoints"][0]["verified"], True, "user breakpoint")
                stops = [session_.step("stepIn")[0][1]]
                stops.extend(session_.step("next")[0][1] for _ in range(4))
                expect(stops, [46, 47, 48, 49, 53], condition)
                dap.response(dap.send("continue", {"threadId": session_.thread}))
                stop = dap.event("stopped", timeout=30)
                expect(stop["body"]["reason"], "breakpoint", "restored breakpoint")
                expect(session_.top()[0]["line"], 93, "restored user breakpoint")
            finally:
                session_.close()
        remaining_source.write_text(original, encoding="utf-8")

        session_ = remaining(93)
        try:
            lines = [session_.step("stepIn")[0][1]]
            for _ in range(9):
                stepped = session_.step("next")
                if session_.last_reason != "step":
                    raise RuntimeError("rethrow step did not resume as a step stop: " +
                                       str(session_.last_reason))
                lines.append(stepped[0][1])
            expect(lines, [61, 62, 63, 64, 65, 69, 70, 73, 75, 93],
                   "direct rethrow step path")
        finally:
            session_.close()

        # Cross-function propagation: stepping from a throw in a callee to a
        # catch handler in its caller uses caller-frame try ranges.
        session_ = remaining(95)
        try:
            expect(session_.step("stepIn")[0],
                   ("m6_remaining.propagates", 106), "propagates step-in")
            expect(session_.step("next")[0],
                   ("m6_remaining.propagates", 107), "call inside try")
            expect(session_.step("stepIn")[0],
                   ("m6_remaining.failWith", 102), "throwing callee step-in")
            expect(session_.step("next")[0],
                   ("m6_remaining.propagates", 110), "cross-function catch")
            expect(session_.step("next")[0],
                   ("m6_remaining.main", 95), "cross-function return")
        finally:
            session_.close()

        # Runtime arithmetic faults are uncatchable: user finally cleanup is
        # not a source stop, no generated step is exposed, and the process
        # exits with the runtime fault diagnostic/status.
        result = subprocess.run([str(compiler), "create", "cli", "m6_fault_matrix"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create fault matrix failed: " +
                               result.stderr.decode("utf-8", "replace"))
        fault_project = work / "m6_fault_matrix"
        fault_source = fault_project / "src" / "m6_fault_matrix" / "main.meo"
        fault_source.write_text(
            (ROOT / "tests" / "tooling/debugger/debugger" / "m6_fault_matrix.meo")
            .read_text(encoding="utf-8"), encoding="utf-8")
        dap = Dap([str(compiler), "debug", "--dap"], fault_source.parent,
                  fault_project / "fault.stderr.log")
        try:
            reply = dap.response(dap.send("initialize", INITIALIZE))
            if not reply.get("success"):
                raise RuntimeError("fault initialize failed")
            launch = dap.send("launch", {})
            dap.event("initialized", timeout=120)
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(fault_source.resolve())},
                "breakpoints": [{"line": 9}, {"line": 11}],
            }))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            stopped = dap.event("stopped", timeout=120)
            thread = stopped["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            cleanup_stop = dap.event("stopped", timeout=120)
            cleanup_frames = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 1,
            }))["body"]["stackFrames"]
            if cleanup_frames[0].get("line") != 11:
                raise RuntimeError("runtime fault did not reach finally cleanup: " +
                                   repr(cleanup_frames))
            dap.response(dap.send("next", {"threadId": thread}), timeout=120)
            outputs = []
            stopped_after_continue = False
            exit_code = None
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                if dap.pending:
                    message = dap.pending.popleft()
                else:
                    message = dap.receive(timeout=max(1, deadline - time.monotonic()))
                if message.get("type") != "event":
                    continue
                if message.get("event") == "output":
                    outputs.append(message.get("body", {}).get("output", ""))
                elif message.get("event") == "stopped":
                    stopped_after_continue = True
                    break
                elif message.get("event") == "exited":
                    exit_code = message.get("body", {}).get("exitCode")
                    break
            if exit_code != 1:
                raise RuntimeError("runtime fault exit code was not 1: " + repr(exit_code))
            if "MEO integer arithmetic error" not in "".join(outputs):
                raise RuntimeError("runtime fault diagnostic missing: " + repr(outputs))
            if stopped_after_continue:
                raise RuntimeError("runtime fault exposed a generated/unexpected stop")
        finally:
            dap.close()

        # The sidecar carries handler destination metadata for a future
        # throw-stepping implementation (catch/finally entry ranges).
        map_data = json.loads((remaining_project / "build" / "debug" /
                               "m6_remaining.meodbg.json").read_text(encoding="utf-8"))
        source_bytes = remaining_source.read_bytes()

        def line_of(offset):
            return source_bytes[:offset].count(b"\n") + 1

        handlers = []
        for handler in map_data.get("handlers", []):
            function = map_data["functions"][handler["function_id"]]["name"]
            handlers.append((
                handler["kind"], function,
                line_of(handler["try_begin"]), line_of(handler["try_end"]),
                line_of(handler["begin"]), line_of(handler["end"]),
            ))
        expect(sorted(handlers), sorted([
            ("catch", "catches", 48, 51, 53, 53),
            ("finally", "catches", 48, 51, 55, 55),
            ("catch", "rethrows", 63, 71, 73, 73),
            ("catch", "rethrows", 64, 67, 69, 70),
            ("catch", "propagates", 107, 108, 110, 110),
        ]), "handler metadata")
        throw_sites = []
        for site in map_data.get("throws", []):
            function = map_data["functions"][site["function_id"]]["name"]
            throw_sites.append((site["kind"], function,
                                line_of(site["begin"]), line_of(site["end"])))
        expect(sorted(throw_sites), sorted([
            ("throw", "catches", 49, 49),
            ("throw", "rethrows", 65, 65),
            ("rethrow", "rethrows", 70, 70),
            ("throw", "failWith", 102, 102),
        ]), "throw-site metadata")

        print("PASS debug stepping policy")
        print("main step-over: 67 -> 68..75, no generated cleanup stops")
        print("method/generic/closure/generic-frame step-in and caller step-out verified")
        print("switch, try/finally and while source stops verified")
        print("short-circuit, for-in and interface dispatch source stops verified")
        print("catch-handler/finally and outer-catch cleanup stepping verified")
        print("direct and cross-function throw/rethrow stepping verified")
        print("runtime arithmetic fault reaches finally cleanup, then exits 1 with diagnostic")
        print("throw/rethrow site metadata verified in the published sidecar")
    finally:
        temp.cleanup()


if __name__ == "__main__":
    main()
