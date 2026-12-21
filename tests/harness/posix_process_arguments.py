"""Shared Linux and macOS process argument and exit-status checks."""

import errno
import json
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def check_process_arguments(compiler, cc, env):
    with tempfile.TemporaryDirectory(prefix="vo4-argv-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, executable = app / "main.vo4", app / "main"

        def run(command, status=0):
            result = subprocess.run(command, cwd=root, env=env, capture_output=True,
                                    text=True, encoding="utf-8", timeout=120)
            if result.returncode != status:
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        process_cases = json.loads((ROOT / "tests" / "fixtures" / "process_arguments_cases.json")
                                   .read_text(encoding="utf-8"))
        source.write_text(process_cases["programs"]["arguments"], encoding="utf-8")
        run([compiler, source])
        prefix = "count:0\ntrue\ntrue\ntrue\n"
        if run([executable]).stdout != prefix:
            raise RuntimeError("Empty process arguments were incorrect")
        if run([executable, "alpha", "", "two words", "café"]).stdout != (
                "count:4\ntrue\ntrue\ntrue\narg:alpha\narg:\narg:two words\narg:café\n"):
            raise RuntimeError("Process arguments were incorrect")
        invalid = subprocess.run([os.fsencode(executable), b"first", b"\xff"], cwd=root, env=env,
                                 capture_output=True, timeout=30)
        if invalid.returncode != 0 or invalid.stdout != (
                f"count:2\ntrue\ntrue\ntrue\narg:first\nerror:encoding:{errno.EILSEQ}\n".encode()):
            raise RuntimeError(f"Invalid argument encoding was not reported: {invalid.stdout!r} {invalid.stderr!r}")
        source.write_text(process_cases["programs"]["scheduled"], encoding="utf-8")
        run([compiler, source])
        if (run([executable, "two words", "café😀"], status=2).stdout != "café😀\ntwo words\n" or
                run([executable]).stdout != "absent\nmissing\n"):
            raise RuntimeError("Scheduled process arguments or status were incorrect")
        source.write_text(process_cases["programs"]["allocation"], encoding="utf-8")
        run([compiler, "--emit-c", source, root / "program.c"])
        probe = root / "process-allocation"
        run([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
             "-I", root, "-o", probe, ROOT / "tests" / "fixtures" / "allocation_probe.c"])
        for failure in range(1, 33):
            result = subprocess.run([str(probe), str(failure), "payload"], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout == "true\n" and not result.stderr:
                if failure == 1:
                    raise RuntimeError("Process argument allocation sweep exercised no failures")
                break
            if (result.returncode != 1 or "VO4 string allocation failed" not in result.stderr or
                    "live allocation at exit" in result.stderr or "allocation accounting mismatch" in result.stderr):
                raise RuntimeError(f"Process argument allocation failure {failure} leaked: {result.stderr}")
        else:
            raise RuntimeError("Process argument allocation sweep exceeded its limit")
        print(f"PASS process arguments, scheduled access, UTF-8 and {failure - 1} allocation failures")
        source.write_text("module app; import std.console { print }; import builtin.process as p; void main() { "
                          "p.setExitCode(41); try { p.setExitCode(-1); } "
                          "catch (p.ProcessError v_error) { print(v_error.v_operation); } "
                          "p.setExitCode(300); }", encoding="utf-8")
        run([compiler, source])
        if run([executable], status=44).stdout != "exitCode\n":
            raise RuntimeError("Process exit code or invalid-code handling was incorrect")
