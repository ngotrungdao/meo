#!/usr/bin/env python3
"""Read-only debugger hover/watch evaluation regression for paused Meo frames."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import queue
import subprocess
import sys
import tempfile
import time

from tests.tooling.debugger.debug_engine_probe import Dap


# Test package only. Count runtime allocator transitions across each pause,
# including balanced allocate/free pairs, and verify shutdown independently.
LEDGER = r"""
#include <stdlib.h>
#include <stdint.h>
static int64_t events, outstanding, snapshot;
static void checkExit(void) {
    if (outstanding || !events) abort();
}
static void checkpoint(void) {
    static int installed;
    if (!installed && atexit(checkExit)) abort();
    installed = 1;
    snapshot = events;
}
static void verifyPause(void) {
    if (events != snapshot) abort();
}
static void *recordNew(void *ptr) {
    ++events;
    if (ptr) ++outstanding;
    return ptr;
}
/* Preserve the runtime allocator underneath the ledger. Channel programs
   install their charged heap before loading this native header. */
static void *recordAlloc(size_t n) {
    return recordNew(malloc(n));
}
static void *recordCalloc(size_t n, size_t width) {
    return recordNew(calloc(n, width));
}
static void *recordResize(void *old, size_t n) {
    ++events;
    int fresh = !old;
    void *ptr = realloc(old, n);
    if (fresh && ptr) ++outstanding;
    return ptr;
}
static void recordDrop(void *ptr) {
    if (ptr) { ++events; --outstanding; }
    free(ptr);
}
#undef malloc
#undef calloc
#undef realloc
#undef free
#define malloc(n) recordAlloc(n)
#define calloc(n,w) recordCalloc(n,w)
#define realloc(p,n) recordResize(p,n)
#define free(p) recordDrop(p)
"""

SOURCE = """module evaluate_probe;

import std.console { print };
extern "C" void checkpoint();
extern "C" void verifyPause();

final int64 twelve = 3 * 4;
record Pair { int64 xValue; int64 yValue; }
enum Color : uint8 { Red = 1, Green = 2 }

record Box { Pair pairValue; }
class Child { int64 numberValue; }
class GradeReport { int64 physicGrade = 42; }
class Student { embed GradeReport report = new GradeReport(); }
class Classroom { embed List<embed Student> students = new List<embed Student>(); }
class School { embed List<embed Classroom> classes = new List<embed Classroom>(); }
class Counter {
    embed Child childData = new Child();
    int64 valueData;
    constructor(int64 startValue) {
        this.valueData = startValue;
        unsafe { checkpoint(); }
        int64 markerValue = 0;
        unsafe { verifyPause(); }
    }
    int64 bump(int64 by) {
        this?.valueData = this?.valueData + by;
        return this?.valueData;
    }
}

int64 inspect(int64 aValue, int64 bValue) {
    final Pair pairValue = Pair(11, twelve);
    own Channel<Box> boxes = new Channel<Box>(1, 4096);
    Sender<Box> tx = boxes.sender();
    Receiver<Box> rx = boxes.receiver();
    if (tx.trySend(Box(pairValue)) != ChannelStatus.Sent) { return 0; }
    Box boxValue;
    ReceiveResult<Box> delivery1 = rx.tryReceive(); if (delivery1.status == ChannelStatus.Received) { boxValue = delivery1.value; } if (delivery1.status != ChannelStatus.Received) { return 0; }
    ReceiveResult<Box> missed = rx.tryReceive();
    boxes.close();
    ReceiveResult<Box> closedResult = rx.receive();
    final string textValue2 = "héllo🌍";
    string emptyValue = "";
    weak Child absent = null;
    int64 resolved = absent?.numberValue ?? -7;
    string some = "雪";
    string longValue = "LONG_TEXT";
    if (aValue < bValue) {
        int64 gone = 13;
    }
    bool okValue = aValue < bValue;
    Color color = Color.Green;
    int8 signedBits = -3 >> aValue;
    uint8 octalBits = (0o17 << bValue) & 0xFF;
    int64 sumValue = aValue + bValue;
    unsafe { checkpoint(); }
    int64 checkedValue = sumValue;
    unsafe { verifyPause(); }
    return checkedValue;
}

void main() {
    int64 valueData = inspect(1, 2);
    own Counter counterOwner = new Counter(10);
    counterOwner.childData = new Child();
    own List<int64> items = new List<int64>();
    items.add(17);
    items.add(31);
    own List<int8> tiny = new List<int8>();
    tiny.add(-7);
    own List<uint32> wide = new List<uint32>();
    wide.add(4000000000);
    own List<bool> bits = new List<bool>();
    bits.add(false);
    own List<char4> codes = new List<char4>();
    codes.add((65).toChar4());
    own List<float32> fractions = new List<float32>();
    fractions.add(1.5);
    own List<float64> doubles = new List<float64>();
    doubles.add(-2.25);
    own School school = new School();
    school.classes = new List<embed Classroom>();
    school.classes?.add(new Classroom());
    school.classes?.[0]?.students = new List<embed Student>();
    school.classes?.[0]?.students?.add(new Student());
    school.classes?.[0]?.students?.add(new Student());
    school.classes?.[0]?.students?.add(new Student());
    school.classes?.[0]?.students?.[2]?.report = new GradeReport();
    int64 resultValue = counterOwner.bump(1);
    unsafe { checkpoint(); }
    int64 beforeValue = counterOwner.valueData;
    unsafe { verifyPause(); }
    print(`COUNTER=${counterOwner.valueData}`);
    if (valueData + resultValue == 999) {
        return;
    }
}
""".replace("LONG_TEXT", "a" * 4095 + "🌍")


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
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[native]\nsource="ledger.h"\n')
        (project / "ledger.h").write_text(LEDGER, encoding="utf-8")
        source.write_text(SOURCE, encoding="utf-8")
        lines = SOURCE.splitlines()
        inspect_line = next(i for i, line in enumerate(lines, 1)
                            if "int64 checkedValue =" in line)
        constructor_line = next(i for i, line in enumerate(lines, 1)
                                if "int64 markerValue" in line)
        main_line = next(i for i, line in enumerate(lines, 1)
                         if "int64 beforeValue" in line)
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
                                   repr((stopped, stack, list(dap.pending)[-4:])))
            frame = stack[0]["id"]
            old_frame = frame
            scopes = dap.response(dap.send("scopes", {"frameId": frame}))["body"]["scopes"]
            ref = next(x["variablesReference"] for x in scopes if x["name"] == "Locals")
            values = dap.response(dap.send("variables", {"variablesReference": ref}))["body"]["variables"]
            locals_by_name = {v["name"]: v for v in values}
            for name in ("delivery1", "missed", "closedResult"):
                children = dap.response(dap.send("variables", {
                    "variablesReference": locals_by_name[name]["variablesReference"],
                }))["body"]["variables"]
                names = {child["name"] for child in children}
                assert "status" in names and ("value" in names) == (name == "delivery1"), children
            expect_value(dap, frame, "signedBits", "-2", "int8")
            expect_value(dap, frame, "octalBits", "60", "uint8")
            expect_value(dap, frame, "delivery1.value.pairValue.yValue", "12", "int64")
            for name in ("missed", "closedResult"):
                expect_rejected(dap, frame, name + ".value", "payload unavailable")
            if "gone" in locals_by_name:
                raise RuntimeError("out-of-scope local visible")
            expect_rejected(dap, frame, "gone", "out of scope")
            for name, expected in {
                "textValue2": '"héllo🌍" [10 bytes]', "emptyValue": '"" [0 bytes]',
                "resolved": "-7", "some": '"雪" [3 bytes]',
                "longValue": '"' + "a" * 4095 + '" [4099 bytes, truncated]',
                "pairValue": "Pair", "boxValue": "Box",
            }.items():
                local = locals_by_name[name]
                if local["value"] != expected:
                    raise RuntimeError(f"wrong {name} preview {local['value'][-65:]!r}")
                for context in ("hover", "watch"):
                    expect_value(dap, frame, name, expected, local["type"], context)
            box = evaluate(dap, frame, "boxValue", "watch")["body"]
            for child, value in (("pairValue", "Pair"), ("yValue", "12")):
                fields = dap.response(dap.send("variables", {
                    "variablesReference": box["variablesReference"],
                }))["body"]["variables"]
                box = next((field for field in fields if field["name"] == child), None)
                if not box or box["value"] != value:
                    raise RuntimeError("aggregate expansion mismatch: " + repr((child, fields)))
            expect_value(dap, frame, "boxValue.pairValue.yValue", "12", "int64")
            expect_rejected(dap, frame, "pairValue[0]", "index")
            expect_value(dap, frame, "aValue", "1", "int64")
            expect_value(dap, frame, "bValue", "2", "int64", "watch")
            expect_value(dap, frame, "sumValue", "3", "int64")
            expect_value(dap, frame, "okValue", "true", "bool")
            expect_value(dap, frame, "color", "Color(2)", "Color")
            expect_value(dap, frame, "pairValue.yValue", "12", "int64")
            expect_rejected(dap, frame, "aValue + 1", "field paths")
            for bad in ("aValue << 1", "*aValue", "&aValue", "pairValue->xValue", "aValue = 2", "aValue++", "v_" + "a" * 512):
                expect_rejected(dap, frame, bad, "field paths")
            for bad in ("boxValue.missing.yValue", "boxValue.pairValue.yValue()", "boxValue.pairValue.yValue.extra"):
                expect_rejected(dap, frame, bad, "unavailable")
            if dap.response(dap.send("readMemory", {"memoryReference": "0x0", "count": 1})).get("success"):
                raise RuntimeError("client memory request accepted")
            expect_rejected(dap, frame, "٣bad", "field paths")
            expect_rejected(dap, frame, "★missing", "not a local")
            expect_rejected(dap, frame, "missingValue", "not a local")
            stale = evaluate(dap, 999999, "aValue")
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
            expect_rejected(dap, old_frame, "aValue", "no longer available")
            if dap.response(dap.send("variables", {"variablesReference": ref})).get("success"):
                raise RuntimeError("stale variable reference accepted")
            expect_rejected(dap, frame, "markerValue", "out of scope")
            expect_value(dap, frame, "this.childData.numberValue", "0", "int64")
            expect_value(dap, frame, "this.childData.numberValue", "0", "int64", "watch")
            expect_value(dap, frame, "this.valueData", "10", "int64")
            expect_value(dap, frame, "startValue", "10", "int64")

            dap.send("continue", {"threadId": thread})
            stopped = dap.event("stopped", timeout=60)
            stack = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 8,
            }), timeout=30)["body"]["stackFrames"]
            if not stack or stack[0].get("name") != "evaluate_probe.main":
                raise RuntimeError("main print stop was not reached: " + repr(stack))
            frame = stack[0]["id"]
            expect_value(dap, frame, "counterOwner.valueData", "11", "int64")
            expect_value(dap, frame, "counterOwner.childData.numberValue", "0", "int64", "watch")
            main_ref = dap.response(dap.send("scopes", {"frameId": frame}))["body"]["scopes"][0]["variablesReference"]
            main_vars = dap.response(dap.send("variables", {"variablesReference": main_ref}))["body"]["variables"]
            if not any(v["name"] == "items" and v["type"] == "List<int64>" for v in main_vars):
                raise RuntimeError("missing concrete list type")
            expect_value(dap, frame, "counterOwner.childData.numberValue", "0", "int64")
            expect_value(dap, frame, "items[1]", "31", "int64")
            path = "school.classes?.[0]?.students?.[2]?.report?.physicGrade"
            expect_value(dap, frame, path, "42", "int64", "watch")
            expect_value(dap, frame, path.replace("[2]", "[1]"), "42", "int64")
            for index in ("[0]", "[2]"):
                expect_rejected(dap, frame, path.replace(index, "[9]"), "bounds")
            for name, value, kind in (("tiny", "-7", "int8"), ("wide", "4000000000", "uint32"),
                                      ("bits", "false", "bool"), ("codes", "65", "char4"),
                                      ("fractions", "1.5", "float32"), ("doubles", "-2.25", "float64")):
                expect_value(dap, frame, name + "[0]", value, kind)
                expect_rejected(dap, frame, name + "[1]", "bounds")
            expect_rejected(dap, frame, "items[2]", "bounds")
            for index in ("-1", "4096", "1+1", "resultValue", "999999999999999999999"):
                expect_rejected(dap, frame, f"items[{index}]", "index")
            expect_value(dap, frame, "resultValue", "11", "int64")
            expect_rejected(dap, frame, "counterOwner.bump(5)", "field access")
            expect_rejected(dap, frame, "counterOwner.valueData = 99", "field access")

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
            reply = dap.response(dap.send("disconnect", {}), timeout=30)
            if not reply.get("success") or dap.process.wait(timeout=30):
                raise RuntimeError("debugger failed to disconnect after evaluation")
        finally:
            dap.close()
    print("PASS Meo debugger read-only evaluate")
    print("locals, parameters, enums, this and value/strong field paths show paused values")
    print("allocator ledger unchanged at all stops, zero outstanding at exit")
    print("calls and assignments are rejected without changing the counter")


if __name__ == "__main__":
    main()
