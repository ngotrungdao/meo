#!/usr/bin/env python3
"""Milestone 5 probe: readable DAP frames and scalar locals from the sidecar."""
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

from tests.tooling.debugger.debug_engine_probe import Dap


ROOT = TESTS.parent
SOURCE = """module m5_probe;

enum Color : uint8 { Red = 1, Green = 2 }
flags Permission { Read, Write, Execute }
class Pair { int64 xValue; int64 yValue; constructor(int64 xValue, int64 yValue) { this.xValue = xValue; this.yValue = yValue; } }

int64 add(int64 aValue, int64 bValue) {
    int64 sumValue = aValue + bValue;
    bool positive = (sumValue > 0);
    Color color = Color.Green;
    Permission access = Permission.Read | Permission.Write;
    bool hasValue = false;
    int64 resolved = 7;
    string textValue2 = "hello";
    string unicode = "héllo";
    own Pair pairOwner = new Pair(11, 12);
    NativePtr mut = null;
    NativeConstPtr constValue = null;
    float64 floatValue = 1.5;
    return sumValue;
}

void main() {
    int64 readyValue = 1;
    int64 valueData = add(readyValue, 2);
    if (valueData == 999) {
        return;
    }
}
"""


def run(command, cwd):
    result = subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError("command failed:\n" + result.stderr.decode("utf-8", "replace"))
    return result


def drive(compiler, caller, source, raw_c=False):
    env_name = "MEO_DEBUG_RAW_C"
    previous = os.environ.get(env_name)
    if raw_c:
        os.environ[env_name] = "1"
    elif env_name in os.environ:
        del os.environ[env_name]
    log_path = caller.parent.parent / ("raw-dap.stderr.log" if raw_c else "view-dap.stderr.log")
    dap = Dap([str(compiler), "debug", "--dap"], caller, log_path)
    try:
        reply = dap.response(dap.send("initialize", {
            "clientID": "meo-view-probe", "adapterID": "lldb",
            "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
            "supportsVariableType": True, "supportsConfigurationDoneRequest": True,
        }))
        if not reply.get("success"):
            raise RuntimeError("initialize failed")
        launch = dap.send("launch", {})
        dap.event("initialized", timeout=120)
        reply = dap.response(dap.send("setBreakpoints", {
            "source": {"path": str(source.resolve())},
            "breakpoints": [{"line": SOURCE.splitlines().index("    return sumValue;") + 1}],
        }))
        points = reply.get("body", {}).get("breakpoints", [])
        if not points or not points[0].get("verified"):
            raise RuntimeError("breakpoint was not verified: " + json.dumps(reply))
        dap.response(dap.send("configurationDone", {}))
        dap.response(launch, timeout=120)
        stopped = dap.event("stopped", timeout=120)
        thread_id = stopped["body"]["threadId"]
        frames = dap.response(dap.send("stackTrace", {
            "threadId": thread_id, "startFrame": 0, "levels": 32,
        }))["body"]["stackFrames"]
        scopes = dap.response(dap.send("scopes", {"frameId": frames[0]["id"]}))["body"]["scopes"]
        locals_scope = next((scope for scope in scopes if scope.get("name") == "Locals"), None)
        if not locals_scope:
            raise RuntimeError("no Locals scope")
        variables = dap.response(dap.send("variables", {
            "variablesReference": locals_scope["variablesReference"],
        }))["body"]["variables"]
        pair_fields = []
        for item in variables:
            if item.get("name") == "pairOwner" and item.get("variablesReference"):
                pair_fields = dap.response(dap.send("variables", {
                    "variablesReference": item["variablesReference"],
                }))["body"]["variables"]
                break
        outer_variables = []
        if len(frames) > 1:
            outer_scopes = dap.response(dap.send("scopes", {
                "frameId": frames[1]["id"],
            }))["body"]["scopes"]
            outer_locals = next((scope for scope in outer_scopes
                                 if scope.get("name") == "Locals"), None)
            if outer_locals:
                outer_variables = dap.response(dap.send("variables", {
                    "variablesReference": outer_locals["variablesReference"],
                }))["body"]["variables"]
        dap.send("continue", {"threadId": thread_id})
        dap.event("exited", timeout=30)
        disconnect = dap.send("disconnect", {})
        dap.response(disconnect, timeout=30)
        dap.process.wait(timeout=30)
        return frames, variables, outer_variables, pair_fields
    finally:
        dap.close()
        if raw_c:
            os.environ[env_name] = "1"
        elif previous is None:
            os.environ.pop(env_name, None)
        else:
            os.environ[env_name] = previous


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    parser.add_argument("--keep", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    temp = tempfile.TemporaryDirectory(prefix="meo-m5-view-")
    work = Path(temp.name)
    try:
        run([str(compiler), "create", "cli", "m5_probe"], work)
        project = work / "m5_probe"
        source = project / "src" / "m5_probe" / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")
        frames, variables, outer_variables, pair_fields = drive(
            compiler, source.parent, source)
        names = [frame.get("name") for frame in frames]
        if names != ["m5_probe.add", "m5_probe.main"]:
            raise RuntimeError("frames were not presented/filtered as Meo frames: " + repr(names))
        variables = {item["name"]: item for item in variables}
        expected = {"aValue": ("int64", "1"), "bValue": ("int64", "2"),
                    "sumValue": ("int64", "3"), "positive": ("bool", "true"),
                    "color": ("Color", "Color(2)"),
                    "access": ("Permission", "Permission(3)"),
                    "hasValue": ("bool", "false"),
                    "resolved": ("int64", "7"),
                    "textValue2": ("string", "\"hello\" [5 bytes]"),
                    "unicode": ("string", "\"héllo\" [6 bytes]"),
                    "mut": ("NativePtr", "<unavailable>"),
                    "constValue": ("NativeConstPtr", "<unavailable>"),
                    "floatValue": ("float64", None),
                    "pairOwner": ("Pair", None)}
        if set(variables) != set(expected):
            raise RuntimeError("locals were not the sidecar's source locals: " +
                               repr(sorted(variables)))
        for name, (type_name, value) in expected.items():
            if variables[name].get("type") != type_name or (value is not None and \
                    variables[name].get("value") != value):
                raise RuntimeError("wrong presented local " + name + ": " +
                                   json.dumps(variables[name]))
        pair_fields = {item["name"]: item for item in pair_fields}
        if set(pair_fields) != {"xValue", "yValue"} or \
                pair_fields["xValue"].get("type") != "int64" or \
                pair_fields["xValue"].get("value") != "11" or \
                pair_fields["yValue"].get("value") != "12":
            raise RuntimeError("class fields were not mapped from the sidecar: " +
                               json.dumps(pair_fields))
        if any(name.startswith("meo_") for name in variables):
            raise RuntimeError("generated temporaries leaked into presented locals")
        outer_variables = {item["name"]: item for item in outer_variables}
        if set(outer_variables) != {"readyValue"} or \
                outer_variables["readyValue"].get("type") != "int64":
            raise RuntimeError("selected non-top frame did not use its own sidecar locals: " +
                               json.dumps(outer_variables))
        previous_inspect = os.environ.get("MEO_DEBUG_OWNERSHIP")
        os.environ["MEO_DEBUG_OWNERSHIP"] = "1"
        try:
            _, inspected, _, _ = drive(compiler, source.parent, source)
            inspected = {item["name"]: item for item in inspected}
            for name in ("mut", "constValue"):
                if inspected[name].get("value") != "<unavailable>" or inspected[name].get("meoOwnership") != "native":
                    raise RuntimeError("native pointer ownership presentation: " + json.dumps(inspected[name]))
        finally:
            if previous_inspect is None:
                os.environ.pop("MEO_DEBUG_OWNERSHIP", None)
            else:
                os.environ["MEO_DEBUG_OWNERSHIP"] = previous_inspect
        raw_frames, raw_variables, _, _ = drive(compiler, source.parent, source, raw_c=True)
        if raw_frames[0].get("name") == "m5_probe.add":
            raise RuntimeError("raw C switch still translated frame names")
        if not any(item["name"].startswith("meo_mark_") for item in raw_variables):
            raise RuntimeError("raw C switch did not expose generated cleanup marks")
        print("PASS debug frame/local presentation")
        print("frames: " + ", ".join(names))
        print("locals: " + ", ".join(f"{key}={variables[key]['value']}:{variables[key]['type']}"
                                      for key in expected))
        if args.keep:
            print("retained: " + str(work))
    finally:
        if args.keep:
            temp._finalizer.detach()
        else:
            temp.cleanup()


if __name__ == "__main__":
    main()
