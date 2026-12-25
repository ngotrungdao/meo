#!/usr/bin/env python3
"""Milestone 6: Meo-level stepping policy through the headless DAP path."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from debug_engine_probe import Dap


ROOT = Path(__file__).resolve().parents[2]
FIXTURE = ROOT / "tests" / "fixtures" / "debugger" / "m3_matrix.meo"
FIXTURE_REMAINING = ROOT / "tests" / "fixtures" / "debugger" / "m6_remaining_matrix.meo"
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
        reply = self.dap.response(self.dap.send("initialize", INITIALIZE))
        if not reply.get("success"):
            raise RuntimeError("initialize failed")
        self.launch = self.dap.send("launch", {})
        self.dap.event("initialized", timeout=120)
        reply = self.dap.response(self.dap.send("setBreakpoints", {
            "source": {"path": str(source.resolve())},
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
            (ROOT / "tests" / "fixtures" / "debugger" / "m6_fault_matrix.meo")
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
