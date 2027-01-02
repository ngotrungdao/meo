#!/usr/bin/env python3
"""Milestone 3 probe: debug map, decoded native lines and a source breakpoint."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.tooling.debugger.debug_engine_probe import Dap


ROOT = TESTS.parent
SOURCE = """module m3_probe;

int64 add(int64 aValue, int64 bValue) {
    int64 sumValue = aValue + bValue;
    return sumValue;
}

void main() {
    int64 valueData = add(1, 2);
    if (valueData == 999) {
        return;
    }
}
"""


def run(command, cwd, label):
    result = subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    if result.returncode:
        raise RuntimeError(label + " failed:\n" + result.stderr.decode("utf-8", "replace"))
    return result


def objdump_path(compiler):
    if sys.platform == "darwin":
        # Apple's objdump does not implement GNU --dwarf=decodedline.
        return None
    if os.name == "nt":
        candidate = compiler.parent / "mingw" / "x86_64-w64-mingw32" / "bin" / "objdump.exe"
        return candidate if candidate.is_file() else None
    return shutil.which("objdump")


def decoded_lines(tool, executable):
    # GNU objdump's Windows narrow argv cannot reliably open a Unicode
    # absolute path. Keep the Unicode project and use its ASCII leaf.
    inspected = subprocess.run([str(tool), "--dwarf=decodedline", executable.name],
                               cwd=executable.parent, stdout=subprocess.PIPE,
                               stderr=subprocess.STDOUT)
    decoded = inspected.stdout.decode("utf-8", "replace")
    if inspected.returncode:
        raise RuntimeError("native line table inspection failed:\n" + decoded[:2000])
    return decoded


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--lldb-dap", type=Path)
    parser.add_argument("--codesign", type=Path,
                        help="macOS: ad-hoc sign the debug executable for LLDB")
    parser.add_argument("--entitlements", type=Path,
                        help="macOS: get-task-allow entitlement plist for the probe")
    parser.add_argument("--keep", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    lldb_dap = (args.lldb_dap or compiler.parent / "llvm" / "bin" /
                ("lldb-dap.exe" if os.name == "nt" else "lldb-dap")).resolve()
    if not lldb_dap.is_file():
        raise RuntimeError("LLDB DAP not found: " + str(lldb_dap))
    temp = tempfile.TemporaryDirectory(prefix="meo-m3-locations-")
    work = Path(temp.name) / "space dir" / "unicodé project"
    work.mkdir(parents=True)
    try:
        run([str(compiler), "create", "cli", "m3_probe"], work, "project creation")
        project = work / "m3_probe"
        source = project / "src" / "m3_probe" / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")
        run([str(compiler), "build", "--debug"], project, "debug build")
        executable = project / "build" / "debug" / ("m3_probe.exe" if os.name == "nt" else "m3_probe")
        sidecar = project / "build" / "debug" / "m3_probe.meodbg.json"
        if not executable.is_file() or not sidecar.is_file():
            raise RuntimeError("debug build did not publish the executable and sidecar")
        first_hash = hashlib.sha256(sidecar.read_bytes()).hexdigest()
        run([str(compiler), "build", "--debug"], project, "second debug build")
        if hashlib.sha256(sidecar.read_bytes()).hexdigest() != first_hash:
            raise RuntimeError("repeated debug build changed the debug map bytes")
        if sys.platform == "darwin" and not args.codesign:
            # This low-level probe launches LLDB directly, bypassing the
            # ad-hoc signing step in meo debug. Sign only our throwaway target.
            import plistlib
            args.codesign = Path("/usr/bin/codesign")
            args.entitlements = project / "probe.plist"
            args.entitlements.write_bytes(plistlib.dumps({"com.apple.security.get-task-allow": True}))
        if args.codesign:
            if not args.entitlements:
                raise RuntimeError("--codesign requires --entitlements")
            run([str(args.codesign), "--force", "--sign", "-", "--entitlements",
                 str(args.entitlements), str(executable)], project, "debug executable signing")
        data = json.loads(sidecar.read_text(encoding="utf-8"))
        if data.get("format") != "meo-debug-map" or data.get("version") != 1:
            raise RuntimeError("unexpected sidecar identity")
        source_path = str(source.resolve())
        source_id = next((item["id"] for item in data["sources"]
                          if Path(item["path"]).resolve() == source.resolve()), None)
        if source_id is None:
            raise RuntimeError("sidecar has no project source record")
        function = next((item for item in data["functions"]
                         if item["qualified_name"] == "m3_probe.add"), None)
        if not function or not function["c_symbol"].startswith("meo_f_"):
            raise RuntimeError("sidecar has no generated symbol for m3_probe.add")
        source_bytes = source.read_bytes()
        lines = set()
        generated_lines = 0
        for statement in data["statements"]:
            if statement["source_id"] != source_id:
                continue
            line = source_bytes[:statement["begin"]].count(b"\n") + 1
            lines.add(line)
            generated = statement["generated"]
            if generated:
                if generated["end_line"] < generated["begin_line"]:
                    raise RuntimeError("sidecar has an inverted generated range")
                generated_lines += 1
        if 5 not in lines or 9 not in lines or not generated_lines:
            raise RuntimeError("sidecar is missing project statement records")
        locals_by_name = {item["name"]: item for item in data["locals"]
                          if item["source_id"] == source_id}
        sumValue = locals_by_name.get("sumValue")
        if (not sumValue or sumValue["c_name"] != "meo_v_" + b"sumValue".hex() or
                sumValue["type"] != "int64" or sumValue["ownership"] != "value" or
                sumValue["parameter"] or not sumValue["scope"] or
                not locals_by_name.get("aValue", {}).get("parameter") or
                not locals_by_name.get("bValue", {}).get("parameter")):
            raise RuntimeError("sidecar is missing local/parameter metadata")
        tool = objdump_path(compiler)
        if tool:
            decoded = decoded_lines(tool, executable)
            if "main.meo" not in decoded or not re.search(r"main\.meo\s+5\s+0x", decoded):
                raise RuntimeError("native line table has no main.meo:5 entry:\n" +
                                   decoded[:2000])
            project_lines = [int(line) for line in re.findall(r"^main\.meo\s+(\d+)\s+0x",
                                                                decoded, re.M)]
            if not project_lines or max(project_lines) > len(SOURCE.splitlines()):
                raise RuntimeError("generated code inherited an out-of-range user line")
        log_path = project / "lldb-dap.stderr.log"
        dap = Dap([str(lldb_dap), "--no-lldbinit"], project, log_path)
        try:
            reply = dap.response(dap.send("initialize", {
                "clientID": "meo-locations-probe", "adapterID": "lldb",
                "linesStartAt1": True, "columnsStartAt1": True, "pathFormat": "path",
                "supportsVariableType": True, "supportsConfigurationDoneRequest": True,
            }))
            if not reply.get("success"):
                raise RuntimeError("initialize failed: " + json.dumps(reply))
            launch = dap.send("launch", {"program": str(executable)})
            dap.event("initialized", timeout=60)
            for pending in dap.pending:
                if pending.get("request_seq") == launch and not pending.get("success"):
                    raise RuntimeError("launch failed: " + json.dumps(pending))
            reply = dap.response(dap.send("setBreakpoints", {
                "source": {"path": source_path}, "breakpoints": [{"line": 5}],
            }))
            breakpoints = reply.get("body", {}).get("breakpoints", [])
            if not reply.get("success") or not breakpoints or not breakpoints[0].get("verified"):
                raise RuntimeError("source breakpoint was not verified: " + json.dumps(reply))
            reply = dap.response(dap.send("configurationDone", {}))
            if not reply.get("success"):
                raise RuntimeError("configurationDone failed: " + json.dumps(reply))
            reply = dap.response(launch, timeout=60)
            if not reply.get("success"):
                raise RuntimeError("launch failed: " + json.dumps(reply))
            stopped = dap.event("stopped", timeout=60)
            thread_id = stopped["body"]["threadId"]
            stack = dap.response(dap.send("stackTrace", {
                "threadId": thread_id, "startFrame": 0, "levels": 4,
            }))
            frames = stack.get("body", {}).get("stackFrames", [])
            if not frames:
                raise RuntimeError("source breakpoint stopped with no frames")
            top = frames[0]
            frame_source = top.get("source", {}).get("path")
            if not frame_source or Path(frame_source).resolve() != source.resolve() or top.get("line") != 5:
                raise RuntimeError("breakpoint did not stop at main.meo:5: " + json.dumps(top))
            continued = dap.send("continue", {"threadId": thread_id})
            exited = dap.event("exited", timeout=30)
            if not dap.response(continued).get("success") or exited.get("body", {}).get("exitCode") != 0:
                raise RuntimeError("debugged program did not exit with status 0")
            print("PASS debug source locations")
            print(f"functions={len(data['functions'])} statements={len(data['statements'])} "
                  f"generated={generated_lines} map_sha256={first_hash[:16]}")
            print(f"breakpoint frame: {top.get('name')} at main.meo:{top.get('line')}")
            if args.keep:
                print("retained: " + str(project))
        finally:
            dap.close()
        source.write_text("module m3_probe;\nvoid main( {\n", encoding="utf-8")
        failed = subprocess.run([str(compiler), "build", "--debug"], cwd=project,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if failed.returncode == 0 or hashlib.sha256(sidecar.read_bytes()).hexdigest() != first_hash:
            raise RuntimeError("failed debug build did not preserve the previous debug map")
        if list((project / "build" / "debug").glob(".meodbg-*")):
            raise RuntimeError("failed debug build left a temporary map file")
        matrix_project = work / "m3_matrix"
        run([str(compiler), "create", "cli", "m3_matrix"], work, "matrix project creation")
        matrix_source = matrix_project / "src" / "m3_matrix" / "main.meo"
        matrix_text = (ROOT / "tests" / "tooling/debugger/debugger" / "m3_matrix.meo").read_text(
            encoding="utf-8")
        matrix_source.write_text(matrix_text, encoding="utf-8")
        run([str(compiler), "build", "--debug"], matrix_project, "matrix debug build")
        matrix = json.loads((matrix_project / "build" / "debug" /
                             "m3_matrix.meodbg.json").read_text(encoding="utf-8"))
        names = {item["qualified_name"] for item in matrix["functions"]}
        generic = next((item for item in matrix["functions"]
                        if item["qualified_name"] == "m3_matrix.identity"), None)
        closure = next((item for item in matrix["functions"] if "<closure" in
                        item["qualified_name"]), None)
        if ("m3_matrix.Counter.constructor" not in names or
                "m3_matrix.Counter.bump" not in names or not generic or not closure or
                not closure["synthetic"] or not generic["generic"] or
                generic["generic"]["arguments"] != ["int64"]):
            raise RuntimeError("matrix map is missing constructor/generic/closure identity")
        matrix_bytes = matrix_source.read_bytes()
        matrix_source_id = next(item["id"] for item in matrix["sources"]
                                if Path(item["path"]).resolve() == matrix_source.resolve())
        matrix_lines = set()
        matrix_generated = set()
        for statement in matrix["statements"]:
            if statement["source_id"] != matrix_source_id:
                continue
            line = matrix_bytes[:statement["begin"]].count(b"\n") + 1
            matrix_lines.add(line)
            if statement["generated"]:
                matrix_generated.add(line)
        needed = [
            "this.valueData = startValue;", "T copyValue = inputValue;", "resultValue = 10;",
            "throw Bad(nValue);", "total = errorValue.codeValue;", "total = total + 1;",
            "total = total + iValue;", "return argValue + 1;",
        ]
        target_lines = {matrix_bytes[:matrix_bytes.index(text.encode())].count(b"\n") + 1:
                        text for text in needed}
        missing = [text for line, text in target_lines.items() if line not in matrix_generated]
        if missing or len(matrix["locals"]) < 15:
            raise RuntimeError("matrix map lacks switch/exception/loop/lambda coverage: " +
                               repr(missing))
        matrix_exe = matrix_project / "build" / "debug" / (
            "m3_matrix.exe" if os.name == "nt" else "m3_matrix")
        if tool:
            matrix_decoded = decoded_lines(tool, matrix_exe)
            missing_table = [line for line in target_lines
                             if not re.search(r"main\.meo\s+%d\s+0x" % line, matrix_decoded)]
            if missing_table:
                raise RuntimeError("native line table lacks matrix source lines: " +
                                   repr(missing_table))
        print(f"matrix: functions={len(matrix['functions'])} statements={len(matrix['statements'])} "
              f"locals={len(matrix['locals'])}")
    finally:
        if args.keep:
            temp._finalizer.detach()
        else:
            temp.cleanup()


if __name__ == "__main__":
    main()
