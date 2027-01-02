#!/usr/bin/env python3
"""Milestone 7 first probe: stop-on-throw filter and runtime trace origin."""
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


ROOT = TESTS.parent
SOURCE = """module m7_exception;

exception Boom {
    int64 codeValue;
}

int64 fail(int64 nValue) {
    throw Boom(nValue);
}

void main() {
    int64 resultValue = fail(7);
}
"""
MESSAGE_SOURCE = """module m7_message;

exception Boom {
    string message;
}

int64 fail(int64 nValue) {
    throw Boom("payload-message");
}

void main() {
    int64 resultValue = fail(7);
}
"""
DYNAMIC_SOURCE = """module m7_dynamic;

exception Boom {
    string message;
}

int64 fail(string message) {
    throw Boom(message);
}

void main() {
    string reasonValue = "dynamic-payload";
    int64 resultValue = fail(reasonValue);
}
"""
AWAIT_SOURCE = """module m7_await;

exception Failure {
    string message;
}

void main() {
    own Task<void> originOwner = async { throw Failure("async-failure"); };
    weak Task<void> origin = &originOwner;
    try {
        await origin;
    }
    catch (Failure errorValue) {
        int64 codeValue = 1;
    }
}
"""
CAUGHT_SOURCE = """module m7_caught;

exception Calm {
    int64 codeValue;
}

int64 fail(int64 nValue) {
    throw Calm(nValue);
}

void main() {
    try {
        int64 resultValue = fail(7);
    } catch (Calm errorValue) {
        int64 codeValue = errorValue.codeValue;
    }
}
"""
LIFETIME_SOURCE = """module m7_lifetime;
import std.console { print };

exception Calm {
    int64 codeValue;
}

int64 fail(int64 nValue) {
    throw Calm(nValue);
}

void main() {
    try {
        own List<int64> items = new List<int64>();
        items.add(1);
        int64 resultValue = fail(7);
    } catch (Calm errorValue) {
        print("caught");
    } finally {
        print("cleanup");
    }
}
"""
INITIALIZE = {
    "clientID": "meo-exception-probe", "adapterID": "lldb",
    "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
    "supportsConfigurationDoneRequest": True,
}


def initialize(dap):
    reply = dap.response(dap.send("initialize", INITIALIZE))
    filters = reply.get("body", {}).get("exceptionBreakpointFilters", [])
    if not any(item.get("filter") == "meo-throw" for item in filters):
        raise RuntimeError("meo-throw exception filter was not advertised: " + repr(filters))
    return dap.send("launch", {})


def stop_at_main(dap, launch, source):
    dap.event("initialized", timeout=120)
    reply = dap.response(dap.send("setBreakpoints", {
        "source": {"path": str(source.resolve())},
        "breakpoints": [{"line": 12}],
    }))
    if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
        raise RuntimeError("main breakpoint was not verified: " + repr(reply))
    dap.response(dap.send("configurationDone", {}))
    dap.response(launch, timeout=120)
    stopped = dap.event("stopped", timeout=120)
    return stopped["body"]["threadId"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    temp = tempfile.TemporaryDirectory(prefix="meo-m7-exception-")
    work = Path(temp.name)
    try:
        result = subprocess.run([str(compiler), "create", "cli", "m7_exception"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr.decode("utf-8", "replace"))
        project = work / "m7_exception"
        source = project / "src" / "m7_exception" / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")

        # Enable the advertised stop-on-throw filter before binding a user
        # breakpoint, then continue into the throwing statement.
        dap = Dap([str(compiler), "debug", "--dap"], source.parent, project / "filter.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            reply = dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-throw"],
            }))
            if not reply.get("success"):
                raise RuntimeError("setExceptionBreakpoints failed")
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(source.resolve())},
                "breakpoints": [{"line": 12}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            stopped = dap.event("stopped", timeout=60)
            if stopped["body"].get("reason") != "exception":
                raise RuntimeError("stop-on-throw reason was not exception: " +
                                   repr(stopped.get("body")))
            if stopped["body"].get("text") != "Boom":
                raise RuntimeError("exception type text was not Boom: " +
                                   repr(stopped.get("body")))
            frames = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 1,
            }))["body"]["stackFrames"]
            if frames[0].get("name") != "m7_exception.fail" or frames[0].get("line") != 8:
                raise RuntimeError("stop-on-throw did not stop at fail:8: " + repr(frames))
            frames = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 2,
            }))["body"]["stackFrames"]
            chain = [(frame.get("name"), frame.get("line")) for frame in frames]
            if chain != [("m7_exception.fail", 8), ("m7_exception.main", 12)]:
                raise RuntimeError("native frames disagree with runtime trace origin: " +
                                   repr(chain))
            info = dap.response(dap.send("exceptionInfo", {"threadId": thread}),
                                timeout=30)["body"]
            if info.get("exceptionId") != "Boom" or \
                    info.get("details", {}).get("typeName") != "Boom" or \
                    "Boom" not in info.get("description", "") or \
                    ":8" not in info.get("description", ""):
                raise RuntimeError("exceptionInfo did not expose type/origin: " + repr(info))
            trace_text = info.get("details", {}).get("stackTrace", "")
            if "m7_exception.fail" not in trace_text or \
                    "m7_exception.main" not in trace_text or \
                    "main.meo:12" not in trace_text:
                raise RuntimeError("exceptionInfo did not expose readable frame chain: " +
                                   repr(trace_text))
            runtime_text = info.get("details", {}).get("runtimeTrace", "")
            if "runtime at " not in runtime_text or ":8" not in runtime_text:
                raise RuntimeError("exceptionInfo did not expose runtime throw trace: " +
                                   repr(runtime_text))
        finally:
            dap.close()

        # Literal exception payload messages are surfaced through exceptionInfo.
        result = subprocess.run([str(compiler), "create", "cli", "m7_message"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create m7_message failed: " +
                               result.stderr.decode("utf-8", "replace"))
        message_project = work / "m7_message"
        message_source = message_project / "src" / "m7_message" / "main.meo"
        message_source.write_text(MESSAGE_SOURCE, encoding="utf-8")
        dap = Dap([str(compiler), "debug", "--dap"], message_source.parent,
                  message_project / "message.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-throw"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(message_source.resolve())},
                "breakpoints": [{"line": 12}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("message-program main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            stopped = dap.event("stopped", timeout=60)
            if stopped["body"].get("reason") != "exception":
                raise RuntimeError("message probe did not stop at exception: " +
                                   repr(stopped.get("body")))
            info = dap.response(dap.send("exceptionInfo", {"threadId": thread}),
                                timeout=30)["body"]
            if "payload-message" not in info.get("details", {}).get("message", "") or \
                    "payload-message" not in info.get("description", ""):
                raise RuntimeError("literal payload message missing from exceptionInfo: " +
                                   repr(info))
        finally:
            dap.close()

        # A non-literal payload message reaches the runtime diagnostic through
        # the generated throw helper's record snapshot.
        result = subprocess.run([str(compiler), "create", "cli", "m7_dynamic"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create m7_dynamic failed: " +
                               result.stderr.decode("utf-8", "replace"))
        dynamic_project = work / "m7_dynamic"
        dynamic_source = dynamic_project / "src" / "m7_dynamic" / "main.meo"
        dynamic_source.write_text(DYNAMIC_SOURCE, encoding="utf-8")
        dap = Dap([str(compiler), "debug", "--dap"], dynamic_source.parent,
                  dynamic_project / "dynamic.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(dynamic_source.resolve())},
                "breakpoints": [{"line": 13}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("dynamic-program main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            outputs = []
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
                elif message.get("event") == "exited":
                    exit_code = message.get("body", {}).get("exitCode")
                    break
            if exit_code != 1 or "message: dynamic-payload" not in "".join(outputs):
                raise RuntimeError("dynamic payload missing from runtime diagnostic: " +
                                   f"exit={exit_code!r} output={''.join(outputs)!r}")
        finally:
            dap.close()

        # The same non-literal payload message is available through
        # exceptionInfo at a throw stop, after the runtime record hook.
        dap = Dap([str(compiler), "debug", "--dap"], dynamic_source.parent,
                  dynamic_project / "dynamic-stop.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-throw"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(dynamic_source.resolve())},
                "breakpoints": [{"line": 13}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("dynamic throw-stop main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            stopped = dap.event("stopped", timeout=60)
            if stopped["body"].get("reason") != "exception" or \
                    stopped["body"].get("text") != "Boom":
                raise RuntimeError("dynamic throw stop missing exception reason: " +
                                   repr(stopped.get("body")))
            frames = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 1,
            }))["body"]["stackFrames"]
            if not frames or frames[0].get("name") != "m7_dynamic.fail" or \
                    frames[0].get("line") != 8:
                raise RuntimeError("dynamic throw stop lost source origin: " + repr(frames))
            info = dap.response(dap.send("exceptionInfo", {"threadId": thread}),
                                timeout=30)["body"]
            if "dynamic-payload" not in info.get("details", {}).get("message", "") or \
                    "dynamic-payload" not in info.get("description", ""):
                raise RuntimeError("dynamic payload missing from exceptionInfo: " +
                                   repr(info))
        finally:
            dap.close()

        # The uncaught filter must also stop on a truly uncaught throw.
        dap = Dap([str(compiler), "debug", "--dap"], source.parent,
                  project / "uncaught-filter.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-uncaught"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(source.resolve())},
                "breakpoints": [{"line": 12}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            stopped = dap.event("stopped", timeout=60)
            if stopped["body"].get("reason") != "exception" or \
                    stopped["body"].get("text") != "Boom":
                raise RuntimeError("meo-uncaught did not produce exception stop: " +
                                   repr(stopped.get("body")))
            frames = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 1,
            }))["body"]["stackFrames"]
            if frames[0].get("line") != 8:
                raise RuntimeError("meo-uncaught stopped at unexpected frame: " + repr(frames))
        finally:
            dap.close()

        # A caught throw is suppressed when only the uncaught filter is on.
        result = subprocess.run([str(compiler), "create", "cli", "m7_caught"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create m7_caught failed: " +
                               result.stderr.decode("utf-8", "replace"))
        caught_project = work / "m7_caught"
        caught_source = caught_project / "src" / "m7_caught" / "main.meo"
        caught_source.write_text(CAUGHT_SOURCE, encoding="utf-8")
        dap = Dap([str(compiler), "debug", "--dap"], caught_source.parent,
                  caught_project / "uncaught-only.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-uncaught"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(caught_source.resolve())},
                "breakpoints": [{"line": 13}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("caught-program main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            unexpected_stop = False
            exit_code = None
            deadline = time.monotonic() + 120
            while time.monotonic() < deadline:
                if dap.pending:
                    message = dap.pending.popleft()
                else:
                    message = dap.receive(timeout=max(1, deadline - time.monotonic()))
                if message.get("type") != "event":
                    continue
                if message.get("event") == "stopped":
                    unexpected_stop = True
                    break
                if message.get("event") == "exited":
                    exit_code = message.get("body", {}).get("exitCode")
                    break
            if unexpected_stop or exit_code != 0:
                raise RuntimeError("meo-uncaught did not suppress a caught throw: " +
                                   f"stopped={unexpected_stop} exit={exit_code!r}")
        finally:
            dap.close()

        # The same caught throw must also stop at the same origin when the
        # all-throws filter (rather than uncaught-only) is enabled.
        dap = Dap([str(compiler), "debug", "--dap"], caught_source.parent,
                  caught_project / "all-throws.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-throw"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(caught_source.resolve())},
                "breakpoints": [{"line": 13}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("caught all-throws main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            stopped = dap.event("stopped", timeout=60)
            if stopped["body"].get("reason") != "exception" or \
                    stopped["body"].get("text") != "Calm":
                raise RuntimeError("caught throw did not stop as exception: " +
                                   repr(stopped.get("body")))
            frames = dap.response(dap.send("stackTrace", {
                "threadId": thread, "startFrame": 0, "levels": 2,
            }))["body"]["stackFrames"]
            chain = [(frame.get("name"), frame.get("line")) for frame in frames]
            if chain != [("m7_caught.fail", 8), ("m7_caught.main", 13)]:
                raise RuntimeError("caught exception origin mismatch: " + repr(chain))
        finally:
            dap.close()

        # Without the filter, the runtime diagnostic must report the same
        # throw origin and source frame chain that the sidecar identifies.
        map_data = json.loads((project / "build" / "debug" / "m7_exception.meodbg.json")
                              .read_text(encoding="utf-8"))
        source_bytes = source.read_bytes()

        def line_of(offset):
            return source_bytes[:offset].count(b"\n") + 1

        throw_sites = [(line_of(site["begin"]), site.get("exception_type"))
                       for site in map_data.get("throws", [])]
        if throw_sites != [(8, "Boom")]:
            raise RuntimeError("unexpected throw site metadata: " + repr(throw_sites))
        boom_fields = map_data["throws"][0].get("fields") or []
        if [(field.get("name"), field.get("type")) for field in boom_fields] != \
                [("codeValue", "int64")]:
            raise RuntimeError("exception payload field metadata missing: " +
                               repr(boom_fields))

        dap = Dap([str(compiler), "debug", "--dap"], source.parent, project / "uncaught.log")
        try:
            launch = initialize(dap)
            thread = stop_at_main(dap, launch, source)
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            outputs = []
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
                elif message.get("event") == "exited":
                    exit_code = message.get("body", {}).get("exitCode")
                    break
            if exit_code != 1:
                raise RuntimeError("uncaught exception exit code was not 1: " + repr(exit_code))
            trace = "".join(outputs)
            if "MEO uncaught exception 'Boom'" not in trace or "main.meo:8" not in trace:
                raise RuntimeError("runtime trace did not report the throw origin: " + repr(trace))
            if "at fail" not in trace or "at main" not in trace:
                raise RuntimeError("runtime trace did not include the frame chain: " + repr(trace))
        finally:
            dap.close()

        # Awaited task failure records the logical await origin for the
        # delivery stop in exceptionInfo, separate from the original throw.
        result = subprocess.run([str(compiler), "create", "cli", "m7_await"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create m7_await failed: " +
                               result.stderr.decode("utf-8", "replace"))
        await_project = work / "m7_await"
        await_source = await_project / "src" / "m7_await" / "main.meo"
        await_source.write_text(AWAIT_SOURCE, encoding="utf-8")
        dap = Dap([str(compiler), "debug", "--dap"], await_source.parent,
                  await_project / "await.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-throw"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(await_source.resolve())},
                "breakpoints": [{"line": 11}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("await-program main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            exception_traces = []
            for _ in range(8):
                dap.response(dap.send("continue", {"threadId": thread}), timeout=30)
                stopped = dap.event("stopped", timeout=20)
                if stopped["body"].get("reason") != "exception":
                    continue
                info = dap.response(dap.send("exceptionInfo", {"threadId": thread}),
                                    timeout=30)["body"]
                exception_traces.append((info.get("details", {}).get("message", ""),
                                         info.get("details", {}).get("stackTrace", ""),
                                         info.get("details", {}).get("runtimeTrace", "")))
                if len(exception_traces) == 2:
                    break
            if len(exception_traces) != 2:
                raise RuntimeError("await probe did not see original and delivery stops: " +
                                   repr(exception_traces))
            if "async-failure" not in exception_traces[0][0] or \
                    "m7_await" not in exception_traces[0][1]:
                raise RuntimeError("original task throw missing origin/message: " +
                                   repr(exception_traces[0]))
            if "awaited by main" not in exception_traces[1][1] or \
                    "main.meo:11" not in exception_traces[1][1] or \
                    "async-failure" not in exception_traces[1][0]:
                raise RuntimeError("delivery stop missing logical await origin: " +
                                   repr(exception_traces[1]))
            if "runtime at " not in exception_traces[1][2] or \
                    ":8" not in exception_traces[1][2]:
                raise RuntimeError("delivery stop lost original runtime throw trace: " +
                                   repr(exception_traces[1]))
        finally:
            dap.close()

        # A debugger pause on the throw must not release or duplicate user
        # cleanup: catch/finally print exactly once and the program exits 0.
        result = subprocess.run([str(compiler), "create", "cli", "m7_lifetime"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create m7_lifetime failed: " +
                               result.stderr.decode("utf-8", "replace"))
        lifetime_project = work / "m7_lifetime"
        lifetime_source = lifetime_project / "src" / "m7_lifetime" / "main.meo"
        lifetime_source.write_text(LIFETIME_SOURCE, encoding="utf-8")
        dap = Dap([str(compiler), "debug", "--dap"], lifetime_source.parent,
                  lifetime_project / "lifetime.log")
        try:
            launch = initialize(dap)
            dap.event("initialized", timeout=120)
            dap.response(dap.send("setExceptionBreakpoints", {
                "filters": ["meo-throw"],
            }))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(lifetime_source.resolve())},
                "breakpoints": [{"line": 16}],
            }))
            if not reply.get("body", {}).get("breakpoints", [{}])[0].get("verified"):
                raise RuntimeError("lifetime-program main breakpoint was not verified: " + repr(reply))
            dap.response(dap.send("configurationDone", {}))
            dap.response(launch, timeout=120)
            thread = dap.event("stopped", timeout=120)["body"]["threadId"]
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            stopped = dap.event("stopped", timeout=60)
            if stopped["body"].get("reason") != "exception" or \
                    stopped["body"].get("text") != "Calm":
                raise RuntimeError("lifetime probe did not stop at throw: " +
                                   repr(stopped.get("body")))
            dap.response(dap.send("continue", {"threadId": thread}), timeout=120)
            outputs = []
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
                elif message.get("event") == "exited":
                    exit_code = message.get("body", {}).get("exitCode")
                    break
            text = "".join(outputs)
            if exit_code != 0 or text.count("caught") != 1 or text.count("cleanup") != 1:
                raise RuntimeError("debugger pause changed cleanup behavior: " +
                                   f"exit={exit_code!r} output={text!r}")
        finally:
            dap.close()

        print("PASS Meo exception debugging probe")
        print("meo-throw/meo-uncaught filters stop; caught throws are suppressed")
        print("throw stop pause preserves exactly-once catch/finally cleanup")
    finally:
        temp.cleanup()


if __name__ == "__main__":
    main()
