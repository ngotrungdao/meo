#!/usr/bin/env python3
"""Milestone 4 probe: drive `vo4c debug --dap` end to end."""

import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

from debug_engine_probe import Dap


ROOT = Path(__file__).resolve().parents[2]
SOURCE = """module m4_probe;

import std.process as process;
import std.filesystem as fs;

void main() {
    string v_arg = process.argumentAt(0) ?? "missing";
    NativeBuffer s_bytes = new NativeBuffer(4);
    try {
        int64 v_count = fs.readAt("launch_marker.txt", s_bytes, 0);
        if (process.argumentCount() == 2 && v_arg == "alpha beta" && v_count == 4) {
            process.setExitCode(7);
        } else {
            process.setExitCode(11);
        }
    } catch (fs.FileError v_error) {
        process.setExitCode(13);
    } catch (process.ProcessError v_process_error) {
        process.setExitCode(14);
    }
}
"""


def run(command, cwd, env=None):
    result = subprocess.run(command, cwd=cwd, env=env, stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError("command failed:\n" + result.stderr.decode("utf-8", "replace"))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    parser.add_argument("--keep", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if args.lldb_dap:
        os.environ["VO4_LLDB_DAP"] = str(args.lldb_dap.resolve())
    temp = tempfile.TemporaryDirectory(prefix="vo4-m4-dap-")
    work = Path(temp.name)
    try:
        run([str(compiler), "create", "cli", "m4_probe"], work)
        project = work / "m4_probe"
        caller = project / "src" / "m4_probe"
        source = caller / "main.vo4"
        source.write_text(SOURCE, encoding="utf-8")
        (caller / "launch_marker.txt").write_text("MARK", encoding="utf-8")
        command = [str(compiler), "debug", "--dap", "--", "alpha beta", "--second"]
        log_path = work / "lldb-dap.stderr.log"
        dap = Dap(command, caller, log_path)
        try:
            reply = dap.response(dap.send("initialize", {
                "clientID": "vo4-dap-probe", "adapterID": "lldb",
                "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
                "supportsVariableType": True, "supportsConfigurationDoneRequest": True,
            }))
            if not reply.get("success"):
                raise RuntimeError("initialize failed: " + json.dumps(reply))
            launch = dap.send("launch", {
                "program": str(work / "does-not-exist.exe"),
                "cwd": str(work / "does-not-exist"),
                "args": ["wrong"],
            })
            dap.event("initialized", timeout=120)
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": str(source.resolve())},
                "breakpoints": [{"line": 7}],
            }))
            points = reply.get("body", {}).get("breakpoints", [])
            if not reply.get("success") or not points or not points[0].get("verified"):
                raise RuntimeError("source breakpoint was not verified: " + json.dumps(reply))
            reply = dap.response(dap.send("configurationDone", {}))
            if not reply.get("success"):
                raise RuntimeError("configurationDone failed: " + json.dumps(reply))
            reply = dap.response(launch, timeout=120)
            if not reply.get("success"):
                raise RuntimeError("launch failed: " + json.dumps(reply))
            stopped = dap.event("stopped", timeout=120)
            thread_id = stopped["body"]["threadId"]
            stack = dap.response(dap.send("stackTrace", {
                "threadId": thread_id, "startFrame": 0, "levels": 4,
            }))
            frames = stack.get("body", {}).get("stackFrames", [])
            if not frames:
                raise RuntimeError("breakpoint stop had no stack frames")
            top = frames[0]
            frame_path = top.get("source", {}).get("path")
            if not frame_path or Path(frame_path).resolve() != source.resolve() or \
                    top.get("line") != 7:
                raise RuntimeError("breakpoint was not at m4_probe main.vo4:7: " + json.dumps(top))
            continued = dap.send("continue", {"threadId": thread_id})
            exited = dap.event("exited", timeout=30)
            if not dap.response(continued).get("success"):
                raise RuntimeError("continue failed")
            if exited.get("body", {}).get("exitCode") != 7:
                raise RuntimeError("program did not receive the forwarded args and caller cwd; "
                                   "exited event: " + json.dumps(exited))
            disconnected = dap.send("disconnect", {})
            dap.response(disconnected, timeout=30)
            if dap.process.wait(timeout=30) != 0:
                raise RuntimeError("debug command did not exit cleanly after adapter exit")
            print("PASS debug DAP session")
            print(f"breakpoint: {top.get('name')} at main.vo4:{top.get('line')}; exit=7")
        finally:
            dap.close()
        debug_help = subprocess.run([str(compiler), "debug", "--help"], cwd=caller,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if debug_help.returncode or b"vo4c debug --dap" not in debug_help.stdout:
            raise RuntimeError("debug help is missing")
        empty = work / "empty"
        empty.mkdir()
        no_project = subprocess.run([str(compiler), "debug", "--dap"], cwd=empty,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if not no_project.returncode or b"cannot find vo4.toml" not in no_project.stderr or \
                no_project.stdout:
            raise RuntimeError("debug command did not reject a missing project")
        library = work / "library"
        library.mkdir()
        (library / "vo4.toml").write_text("[package]\nname = \"m4_lib\"\nkind = \"library\"\n",
                                          encoding="utf-8")
        rejected = subprocess.run([str(compiler), "debug", "--dap"], cwd=library,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if not rejected.returncode or b"requires an application package" not in rejected.stderr or \
                rejected.stdout:
            raise RuntimeError("debug command did not reject a library package")
        missing_env = os.environ.copy()
        missing_env["VO4_LLDB_DAP"] = str(work / "missing-lldb-dap")
        missing_debugger = subprocess.run([str(compiler), "debug", "--dap"], cwd=caller,
                                          env=missing_env, stdout=subprocess.PIPE,
                                          stderr=subprocess.PIPE)
        if not missing_debugger.returncode or b"LLDB DAP not found" not in missing_debugger.stderr \
                or missing_debugger.stdout:
            raise RuntimeError("debug command did not reject a missing adapter")
        source.write_text("module m4_probe;\nvoid main( {\n", encoding="utf-8")
        failed_build = subprocess.run([str(compiler), "debug", "--dap"], cwd=caller,
                                      stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if not failed_build.returncode or failed_build.stdout:
            raise RuntimeError("debug command did not report a failed debug build")
        print("PASS debug DAP error paths")
        if args.keep:
            print("retained: " + str(work))
    finally:
        if args.keep:
            temp._finalizer.detach()
        else:
            temp.cleanup()


if __name__ == "__main__":
    main()
