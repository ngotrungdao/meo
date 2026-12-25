#!/usr/bin/env python3
"""Read-only debugger hover/watch evaluation regression for paused Meo frames."""

import argparse
import os
from pathlib import Path
import queue
import subprocess
import sys
import tempfile
import time

from debug_engine_probe import Dap


SOURCE = """module evaluate_probe;

import std.console { print };

struct Pair { int64 v_x; int64 v_y; }
enum Color : uint8 { Red = 1, Green = 2 }

class Counter {
    int64 v_value;
    constructor(int64 v_start) {
        this.v_value = v_start;
        int64 v_marker = 0;
    }
    int64 bump(int64 v_by) {
        this?.v_value = this?.v_value + v_by;
        return this?.v_value;
    }
}

int64 inspect(int64 v_a, int64 v_b) {
    Pair v_pair = Pair(11, 12);
    bool v_ok = v_a < v_b;
    Color v_color = Color.Green;
    int64 v_sum = v_a + v_b;
    return v_sum;
}

void main() {
    int64 v_value = inspect(1, 2);
    Counter s_counter = new Counter(10);
    int64 v_result = s_counter.bump(1);
    int64 v_before = s_counter.v_value;
    print(`COUNTER=${s_counter.v_value}`);
    if (v_value + v_result == 999) {
        return;
    }
}
"""


INITIALIZE = {
    "clientID": "meo-evaluate-probe", "adapterID": "meo",
    "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
    "supportsConfigurationDoneRequest": True,
}


def evaluate(dap, frame_id, expression, context="hover"):
    return dap.response(dap.send("evaluate", {
        "expression": expression,
        "frameId": frame_id,
        "context": context,
    }), timeout=30)


def expect_value(dap, frame_id, expression, result, type_name, context="hover"):
    reply = evaluate(dap, frame_id, expression, context)
    if not reply.get("success"):
        raise RuntimeError("evaluate failed for " + expression + ": " + repr(reply))
    body = reply.get("body", {})
    if body.get("result") != result or body.get("type") != type_name:
        raise RuntimeError("unexpected evaluate result for " + expression + ": " +
                           repr(body))


def expect_rejected(dap, frame_id, expression, fragment):
    reply = evaluate(dap, frame_id, expression)
    text = str(expression)
    if reply.get("success"):
        raise RuntimeError("unsupported expression was evaluated: " + text +
                           " -> " + repr(reply.get("body")))
    if fragment not in (reply.get("message") or ""):
        raise RuntimeError("unclear evaluation rejection for " + text + ": " +
                           repr(reply))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    with tempfile.TemporaryDirectory(prefix="meo-evaluate-") as directory:
        work = Path(directory)
        result = subprocess.run([str(compiler), "create", "cli", "evaluate_probe"],
                                cwd=work, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr)
        project = work / "evaluate_probe"
        source = project / "src" / "evaluate_probe" / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")
        lines = SOURCE.splitlines()
        inspect_line = next(i for i, line in enumerate(lines, 1)
                            if "return v_sum;" in line)
        constructor_line = next(i for i, line in enumerate(lines, 1)
                                if "int64 v_marker" in line)
        main_line = next(i for i, line in enumerate(lines, 1)
                         if "int64 v_before" in line)
        dap = Dap([str(compiler), "debug", "--dap"], project, work / "evaluate.log")
        try:
            dap.response(dap.send("initialize", INITIALIZE), timeout=30)
            launch = dap.send("launch", {
                "type": "meo", "request": "launch",
                "name": "Meo: evaluate probe", "program": str(source),
                "cwd": str(project),
            })
            dap.event("initialized", timeout=120)
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"name": "main.meo", "path": str(source)},
                "breakpoints": [
                    {"line": inspect_line},
                    {"line": constructor_line},
                    {"line": main_line},
                ],
            }), timeout=30)
            verified = reply.get("body", {}).get("breakpoints", [])
            if len(verified) != 3 or not all(item.get("verified") for item in verified):
                raise RuntimeError("evaluate breakpoints were not verified: " +
                                   repr(verified))
            dap.response(dap.send("configurationDone", {}), timeout=30)
            dap.response(launch, timeout=120)

            stopped = dap.event("stopped", timeout=60)
            thread = stopped["body"]["threadId"]
            stack = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 8,
            }), timeout=30)["body"]["stackFrames"]
            if not stack or stack[0].get("name") != "evaluate_probe.inspect":
                raise RuntimeError("evaluate probe did not stop in inspect: " +
                                   repr(stack))
            frame = stack[0]["id"]
            expect_value(dap, frame, "v_a", "1", "int64")
            expect_value(dap, frame, "v_b", "2", "int64", "watch")
            expect_value(dap, frame, "v_sum", "3", "int64")
            expect_value(dap, frame, "v_ok", "true", "bool")
            expect_value(dap, frame, "v_color", "Color(2)", "Color")
            expect_value(dap, frame, "v_pair.v_y", "12", "int64")
            expect_rejected(dap, frame, "v_a + 1", "field paths")
            expect_rejected(dap, frame, "v_missing", "not a local")
            stale = evaluate(dap, 999999, "v_a")
            if stale.get("success") or "no longer available" not in \
                    (stale.get("message") or ""):
                raise RuntimeError("stale frame was not rejected cleanly: " + repr(stale))

            dap.send("continue", {"threadId": thread})
            stopped = dap.event("stopped", timeout=60)
            stack = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 8,
            }), timeout=30)["body"]["stackFrames"]
            if not stack or stack[0].get("name") != "evaluate_probe.Counter.constructor":
                raise RuntimeError("constructor stop was not reached: " + repr(stack))
            frame = stack[0]["id"]
            expect_value(dap, frame, "this.v_value", "10", "int64")
            expect_value(dap, frame, "v_start", "10", "int64")

            dap.send("continue", {"threadId": thread})
            stopped = dap.event("stopped", timeout=60)
            stack = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 8,
            }), timeout=30)["body"]["stackFrames"]
            if not stack or stack[0].get("name") != "evaluate_probe.main":
                raise RuntimeError("main print stop was not reached: " + repr(stack))
            frame = stack[0]["id"]
            expect_value(dap, frame, "s_counter.v_value", "11", "int64")
            expect_value(dap, frame, "v_result", "11", "int64")
            expect_rejected(dap, frame, "s_counter.bump(5)", "field access")
            expect_rejected(dap, frame, "s_counter.v_value = 99", "field access")

            dap.send("continue", {"threadId": thread})
            outputs = []
            exit_code = None
            deadline = time.monotonic() + 60
            try:
                while time.monotonic() < deadline:
                    if dap.pending:
                        message = dap.pending.popleft()
                    else:
                        message = dap.receive(
                            timeout=max(1, deadline - time.monotonic()))
                    if message.get("type") != "event":
                        continue
                    if message.get("event") == "output":
                        outputs.append(message.get("body", {}).get("output", ""))
                    elif message.get("event") == "exited":
                        exit_code = message.get("body", {}).get("exitCode")
                        break
            except queue.Empty:
                raise RuntimeError(
                    "program did not exit after rejected evaluation: poll=" +
                    repr(dap.process.poll()) + " output=" + repr("".join(outputs)))
            text = "".join(outputs)
            if exit_code != 0 or "COUNTER=11" not in text or "COUNTER=16" in text:
                raise RuntimeError("rejected evaluation changed the counter: exit=" +
                                   repr(exit_code) + " output=" + repr(text))
        finally:
            dap.close()
    print("PASS Meo debugger read-only evaluate")
    print("locals, parameters, enums, this and value/strong field paths show paused values")
    print("calls and assignments are rejected without changing the counter")


if __name__ == "__main__":
    main()
