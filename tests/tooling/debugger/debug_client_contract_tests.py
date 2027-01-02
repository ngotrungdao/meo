#!/usr/bin/env python3
"""Milestone 8 Phase 0: exercise the debugger with VS Code-shaped DAP traffic.

The project is a real `meo create cli` application. The first session starts
the adapter from the project root; the second starts it from the source
directory. Both use the initialize fields and launch configuration fields that
VS Code sends, including fields that the adapter must not interpret itself.
"""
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

from tests.tooling.debugger.debug_engine_probe import Dap


SOURCE = """module contract_probe;

int64 square(int64 xValue) {
    int64 yValue = xValue * xValue;
    return yValue;
}

void main() {
    int64 resultValue = square(3);
    if (resultValue == 999) {
        return;
    }
}
"""


INITIALIZE = {
    "clientID": "vscode",
    "clientName": "Visual Studio Code",
    "adapterID": "meo",
    "locale": "en-us",
    "linesStartAt1": True,
    "columnsStartAt1": True,
    "pathFormat": "path",
    "supportsConfigurationDoneRequest": True,
    "supportsExceptionInfoRequest": True,
    "supportsExceptionFilterOptions": True,
    "supportsFunctionBreakpoints": True,
    "supportsConditionalBreakpoints": True,
    "supportsEvaluateForHovers": True,
    "supportsSetVariable": True,
    "supportsStepBack": False,
    "supportsTerminateRequest": True,
    "supportsTerminateThreadsRequest": False,
    "supportsLoadedSourcesRequest": True,
    "supportsDelayedStackTraceLoading": False,
    "supportsLogPoints": True,
    "supportsBreakpointLocationsRequest": True,
    "supportsSteppingGranularity": True,
}


def check_protocol(dap, user_breakpoint_ids):
    leaked = []
    for message in dap.history:
        if message.get("type") == "response":
            sequence = message.get("request_seq")
            if sequence not in dap.sent_sequences:
                leaked.append(("response", sequence, message.get("command")))
        if message.get("type") == "event" and message.get("event") == "breakpoint":
            breakpoint = message.get("body", {}).get("breakpoint") or {}
            if breakpoint.get("id") not in user_breakpoint_ids:
                leaked.append(("breakpoint", breakpoint.get("id"),
                               message.get("body", {}).get("reason")))
    if leaked:
        raise RuntimeError("internal debugger traffic leaked to client: " + repr(leaked[:8]))


def run_session(compiler, project, source, process_cwd, log_name,
                lowercase_path=False):
    log_path = process_cwd / log_name
    dap = Dap([str(compiler), "debug", "--dap"], process_cwd, log_path)
    try:
        reply = dap.response(dap.send("initialize", INITIALIZE), timeout=30)
        capabilities = reply.get("body", {})
        if not capabilities.get("supportsConfigurationDoneRequest"):
            raise RuntimeError("initialize did not advertise configurationDone")
        filters = {item.get("filter") for item in
                   capabilities.get("exceptionBreakpointFilters", [])}
        if not {"meo-throw", "meo-uncaught"} <= filters:
            raise RuntimeError("initialize did not advertise Meo exception filters: " +
                               repr(sorted(filters)))

        launch = dap.send("launch", {
            "type": "meo",
            "name": "Meo: Debug current project",
            "request": "launch",
            "program": str(source),
            "cwd": str(project),
            "args": ["--must-not-replace-cli-args"],
            "env": {"MEO_CLIENT_FAKE": "1"},
            "console": "internalConsole",
            "stopOnEntry": False,
            "sourceFile": str(source),
            "projectRoot": str(project),
            "target": "x86_64",
        })
        dap.event("initialized", timeout=120)
        exception_reply = dap.response(dap.send("setExceptionBreakpoints", {
            "filters": ["meo-throw"],
            "filterOptions": [],
            "exceptionOptions": [],
        }), timeout=30)
        if not exception_reply.get("success"):
            raise RuntimeError("setExceptionBreakpoints failed")
        reply = dap.response(dap.send("setBreakpoints", {
            "source": {
                "name": "main.meo",
                "path": str(source).lower()
                if lowercase_path and os.name == "nt" else str(source),
            },
            "breakpoints": [{"line": 9}],
            "lines": [9],
            "sourceModified": False,
        }), timeout=30)
        breakpoints = reply.get("body", {}).get("breakpoints", [])
        if len(breakpoints) != 1 or not breakpoints[0].get("verified"):
            raise RuntimeError("VS Code-shaped source breakpoint was not verified: " +
                               repr(breakpoints))
        user_breakpoint_ids = {breakpoints[0].get("id")}
        dap.response(dap.send("configurationDone", {}), timeout=30)
        reply = dap.response(launch, timeout=120)
        if not reply.get("success"):
            raise RuntimeError("VS Code-shaped launch failed: " + repr(reply))
        stopped = dap.event("stopped", timeout=120)
        if stopped.get("body", {}).get("reason") != "breakpoint":
            raise RuntimeError("unexpected stop: " + repr(stopped.get("body")))
        thread = stopped["body"]["threadId"]
        frames = dap.response(dap.send("stackTrace", {
            "threadId": thread, "startFrame": 0, "levels": 20,
        }), timeout=30)["body"]["stackFrames"]
        if not frames or frames[0].get("name") != "contract_probe.main" or \
                frames[0].get("line") != 9:
            raise RuntimeError("client stackTrace lost source mapping: " + repr(frames))

        # Let late adapter events drain, then ensure no internal request
        # response or internal function-breakpoint event reached the client.
        while True:
            try:
                dap.receive(timeout=0.25)
            except queue.Empty:
                break
        check_protocol(dap, user_breakpoint_ids)
        return dap, thread
    except BaseException:
        dap.close()
        raise


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    with tempfile.TemporaryDirectory(prefix="meo-m8-phase0-") as directory:
        work = Path(directory)
        result = subprocess.run([str(compiler), "create", "cli", "contract_probe"],
                                cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr.decode("utf-8", "replace"))
        project = work / "contract_probe"
        source = project / "src" / "contract_probe" / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")

        dap, thread = run_session(compiler, project, source, project, "root.log")
        try:
            dap.response(dap.send("continue", {"threadId": thread}), timeout=30)
            exited = dap.event("exited", timeout=30)
            if exited.get("body", {}).get("exitCode") != 0:
                raise RuntimeError("program did not exit 0 after continue: " + repr(exited))
        finally:
            dap.close()

        client_source = source
        if sys.platform == "darwin":
            # Exercise a real alias even if TMPDIR already uses /private/var.
            alias = work / "editor-link"
            alias.symlink_to(source.parent, target_is_directory=True)
            client_source = alias / source.name
        dap, thread = run_session(compiler, project, client_source, source.parent,
                                  "source.log", lowercase_path=True)
        try:
            reply = dap.response(dap.send("disconnect", {
                "restart": False, "terminateDebuggee": True,
            }), timeout=30)
            if not reply.get("success"):
                raise RuntimeError("disconnect failed: " + repr(reply))
            dap.process.wait(timeout=20)
        finally:
            dap.close()

        environment = os.environ.copy()
        environment["MEO_LLDB_DAP"] = str(project / "missing-lldb-dap")
        missing = subprocess.run([str(compiler), "debug", "--dap"], cwd=project,
                                 env=environment, input=b"",
                                 stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                 timeout=60)
        if missing.returncode == 0 or b"LLDB DAP not found" not in missing.stderr:
            raise RuntimeError("missing LLDB diagnostic was unclear: " +
                               missing.stderr.decode("utf-8", "replace"))

    print("PASS Meo VS Code-shaped DAP client contract")
    print("launch from project root and source directory reaches the source breakpoint")
    print("internal function-breakpoint responses/events are hidden from the client")
    print("missing LLDB is reported by the CLI adapter")


if __name__ == "__main__":
    main()
