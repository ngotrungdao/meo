#!/usr/bin/env python3
"""Milestone 4 probe: drive `meo debug --dap` end to end."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import subprocess
import sys
import tempfile

from tests.tooling.debugger.debug_engine_probe import Dap


ROOT = TESTS.parent
SOURCE = """module m4_probe;

import std.process as process;
import std.filesystem as fs;
import helpers { doubleValue };
void main() {
    string argValue = process.argumentOr(0, "missing");
    own NativeBuffer bytesOwner = new NativeBuffer(4); weak NativeBuffer bytesView = bytesOwner;
    try {
        int64 countValue = fs.readAt("launch_marker.txt", bytesView, 0);
        if (process.argumentCount() == 2 && argValue == "alpha beta" && countValue == doubleValue(2)) {
            process.setExitCode(7);
        } else {
            process.setExitCode(11);
        }
    } catch (fs.FileError errorValue) {
        process.setExitCode(13);
    } catch (process.ProcessError process_error) {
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
        os.environ["MEO_LLDB_DAP"] = str(args.lldb_dap.resolve())
    temp = tempfile.TemporaryDirectory(prefix="meo-m4-dap-")
    work = Path(temp.name)
    try:
        run([str(compiler), "create", "cli", "m4_probe"], work)
        project = work / "m4_probe"
        run([str(compiler), "create", "package", "helpers"], project)
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[dependencies]\nhelpers = { path = "helpers" }\n')
        caller = project / "src" / "m4_probe"
        source = caller / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")
        (caller / "launch_marker.txt").write_text("MARK", encoding="utf-8")
        run([str(compiler), "build"], project)
        selected = run([str(compiler), "debug", "--adapter-path"], caller)
        adapter = Path(selected.stdout.decode("utf-8").strip())
        if not adapter.is_absolute() or not adapter.is_file():
            raise RuntimeError(f"invalid adapter selection: {adapter}")
        print("LLDB DAP:", adapter)
        query = [str(compiler), "debug", "--adapter-path"]
        override = dict(os.environ, MEO_LLDB_DAP=str(work))
        invalid = subprocess.run(query, cwd=caller, env=override, capture_output=True)
        if not invalid.returncode or invalid.stdout or b"MEO_LLDB_DAP" not in invalid.stderr:
            raise RuntimeError("directory override was accepted or silently ignored")
        if sys.platform.startswith("linux"):
            override.pop("MEO_LLDB_DAP")
            override["PATH"] = str(work)
            (work / "lldb-dap-23").symlink_to(adapter)
            located = run(query, caller, override)
            if Path(located.stdout.decode().strip()) != adapter:
                raise RuntimeError("versioned Linux adapter discovery failed")
        if sys.platform == "darwin" and not os.getenv("MEO_LLDB_DAP"):
            expected = compiler.parent / "llvm/bin/lldb-dap"
            if not expected.is_file():
                located = run(["/usr/bin/xcrun", "--find", "lldb-dap"], caller)
                expected = Path(located.stdout.decode().strip())
            if not expected.samefile(adapter):
                raise RuntimeError(f"expected {expected}, selected {adapter}")
        command = [str(compiler), "debug", "--dap", "--", "alpha beta", "--second"]
        log_path = work / "lldb-dap.stderr.log"
        dap = Dap(command, caller, log_path)
        try:
            reply = dap.response(dap.send("initialize", {
                "clientID": "meo-dap-probe", "adapterID": "lldb",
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
                raise RuntimeError("breakpoint was not at m4_probe main.meo:7: " + json.dumps(top))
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
            print(f"breakpoint: {top.get('name')} at main.meo:{top.get('line')}; exit=7")
        finally:
            dap.close()
        debug_help = subprocess.run([str(compiler), "debug", "--help"], cwd=caller,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if debug_help.returncode or b"meo debug --dap" not in debug_help.stdout:
            raise RuntimeError("debug help is missing")
        empty = work / "empty"
        empty.mkdir()
        no_project = subprocess.run([str(compiler), "debug", "--dap"], cwd=empty,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if not no_project.returncode or b"cannot find meo.toml" not in no_project.stderr or \
                no_project.stdout:
            raise RuntimeError("debug command did not reject a missing project")
        library = work / "library"
        library.mkdir()
        (library / "meo.toml").write_text("[package]\nname = \"m4_lib\"\nkind = \"library\"\n",
                                          encoding="utf-8")
        rejected = subprocess.run([str(compiler), "debug", "--dap"], cwd=library,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if not rejected.returncode or b"requires an application package" not in rejected.stderr or \
                rejected.stdout:
            raise RuntimeError("debug command did not reject a library package")
        artifacts = project / "build" / "debug"
        before = {p: p.read_bytes() for p in artifacts.iterdir() if p.is_file()}
        if not before or not any(p.name.endswith(".meodbg.json") for p in before):
            raise RuntimeError("missing prior debug artifacts")
        missing_env = os.environ.copy()
        missing_env["MEO_LLDB_DAP"] = str(work / "missing-lldb-dap")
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
        if any(p.read_bytes() != data for p, data in before.items()):
            raise RuntimeError("failed debug build replaced existing artifacts")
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
