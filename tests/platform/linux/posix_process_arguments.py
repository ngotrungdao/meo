"""Shared Linux and macOS process argument and exit-status checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import errno
import json
import os
import subprocess
import tempfile
import sys


ROOT = TESTS.parent



from tests.support.test_support import sweep_io_allocations


def check_process_arguments(compiler, cc, env):
    with tempfile.TemporaryDirectory(prefix="meo-argv-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, executable = app / "main.meo", app / "main"

        def run(command, status=0):
            result = subprocess.run(command, cwd=root, env=env, capture_output=True,
                                    text=True, encoding="utf-8", timeout=120)
            if result.returncode != status:
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        process_cases = json.loads((ROOT / "tests" / "stdlib/process/process_arguments_cases.json")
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
        run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE", "-DMEO_COUNT_ATTEMPTS",
             "-I", root, "-o", probe, ROOT / "tests" / "memory/allocations/providers/allocation_probe.c"])
        sweep_io_allocations(probe, b"", b"true\n", "Process argument copy and print", env=env)
        source.write_text("module app; import std.console { print }; import std.process as p; void main() { "
                          "p.setExitCode(41); try { p.setExitCode(-1); } "
                          "catch (p.ProcessError errorValue) { print(errorValue.operationValue); } "
                          "p.setExitCode(300); }", encoding="utf-8")
        run([compiler, source])
        if run([executable], status=44).stdout != "exitCode\n":
            raise RuntimeError("Process exit code or invalid-code handling was incorrect")
