#!/usr/bin/env python3
"""Verify CLI status, stderr, examples, and allocation cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import shutil
import subprocess
import tempfile

from tests.support.test_support import run_command, sweep_io_allocations


FIXTURES = TESTS
EXAMPLES = FIXTURES.parent / "examples"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "tooling/cli/cli_status_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="meo-cli-tests-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, generated = app / "main.meo", root / "program.c"

        def run(program, arguments=(), fault=None):
            child_env = dict(env)
            if fault:
                child_env["MEO_FS_FAULT"] = fault
            result = subprocess.run([str(program), *map(str, arguments)], cwd=root, env=child_env,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            status = result.returncode
            if os.name == "nt" and status >= 0x80000000:
                status -= 0x100000000
            return status, result.stdout.decode("utf-8", errors="replace"), result.stderr.decode("utf-8", errors="replace")

        def require(command, message):
            if command[0] == cc and os.name == "nt" and (compiler.parent / "mingw").is_dir():
                command = [cc, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                           "--sysroot=" + str(compiler.parent / "mingw"),
                           "--ld-path=" + str(cc.parent / "ld.lld.exe"), "-rtlib=libgcc",
                           "-static", *command[1:]]
            status, text = run_command(command, root, env)
            if status:
                raise RuntimeError(f"{message}: {text}")

        def expect(program, arguments, status, stdout, stderr, message):
            actual = run(program, arguments)
            if actual != (status, stdout, stderr):
                raise RuntimeError(f"{message}: {actual}")

        source.write_text(data["fixture"], encoding="utf-8")
        require([compiler, "--emit-c", source, generated], "CLI fixture compilation failed")
        program = root / "program.exe"
        require([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-o", program, generated], "CLI fixture build failed")
        for arguments, status in (
            ([], 0), (["0", "7"], 7), (["0", "2147483647"], 2147483647),
            (["0", "2147483648"], -2147483648), (["0", "4294967295"], -1),
        ):
            expect(program, arguments, status, "stdout", "stderr", "Exit status case failed")
        for mode in ("invalid", "overflow"):
            expect(program, ["0", mode], 6, "", "exitCode:0", f"Invalid exit status {mode} was not rejected")
        expect(program, ["0", "finally"], 9, "", "finally", "Exit status did not respect finally")
        status, stdout, stderr = run(program, ["0", "fatal"])
        if status != 1 or stdout or "uncaught exception 'Problem'" not in stderr:
            raise RuntimeError(f"Unhandled exception did not override the chosen status: {status} {stdout} {stderr}")
        probe = root / "allocation.exe"
        require([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", probe,
                 FIXTURES / "memory/allocations/providers/allocation_probe.c"], "CLI allocation probe build failed")
        # Replaying the uncaught exit with accounting must preserve its exact trace.
        expect(probe, ["0", "single", "fatal"], 1, "", stderr, "Unhandled exception cleanup failed")
        for mode, status, stdout, stderr in (
            ("7", 7, b"stdout", b"stderr"), ("invalid", 6, b"", b"exitCode:0"),
            ("overflow", 6, b"", b"exitCode:0"), ("finally", 9, b"", b"finally"),
        ):
            sweep_io_allocations(probe, b"", stdout, f"CLI status {mode}", status, stderr,
                                 arguments=[mode], env=env)

        shutil.copyfile(EXAMPLES / "80_cli_status" / "app" / "main.meo", source)
        require([compiler, source], "CLI example build failed")
        example = app / "main.exe"
        expect(example, [], 2, "", "Usage: main <name>\r\n", "CLI usage example failed")
        expect(example, ["Ada"], 0, "Hello, Ada!\r\n", "", "CLI success example failed")
        shutil.copyfile(EXAMPLES / "88_text_copy" / "app" / "main.meo", source)
        require([compiler, source], "Text copy example build failed")
        expect(example, [], 2, "", "Usage: main <source> <destination>\r\n", "Text copy usage failed")
        expect(example, ["one", "two", "three"], 2, "", "Usage: main <source> <destination>\r\n",
               "Text copy extra-argument handling failed")
        input_path, destination = root / "input text.txt", root / "output text.txt"
        contents = b"\xef\xbb\xbfA\x00\xc3\xa9\r\n"
        input_path.write_bytes(contents)
        destination.write_text("old", encoding="utf-8")
        expect(example, [input_path.name, destination.name], 0, "Text copied.\r\n", "", "Text copy replacement failed")
        if destination.read_bytes() != contents:
            raise RuntimeError("Text copy replacement produced incorrect bytes")
        expect(example, [input_path.name, input_path.name], 0, "Text copied.\r\n", "", "Text copy to the same path failed")
        if input_path.read_bytes() != contents:
            raise RuntimeError("Text copy to the same path modified its bytes")
        input_path.write_bytes(b"")
        expect(example, [input_path.name, "new file.txt"], 0, "Text copied.\r\n", "", "Empty text copy failed")
        if (root / "new file.txt").stat().st_size:
            raise RuntimeError("Empty text copy produced nonempty output")
        input_path.write_bytes(b"\xff")
        for arguments, operation in (
            ([input_path.name, destination.name], "encoding"),
            (["missing.txt", destination.name], "open"),
            ([destination.name, "app"], "rename"),
        ):
            status, stdout, stderr = run(example, arguments)
            if (status != 1 or stdout or not re.fullmatch(rf"File error: {operation} \(code \d+\)\r?\n", stderr)
                    or destination.read_bytes() != contents):
                raise RuntimeError(f"Text copy failure case failed: {status} {stdout} {stderr}")
        status, stdout, stderr = run(example, [destination.name, "\ud800"])
        if status != 1 or stdout or stderr != "Process error: encoding (code 1113)\r\n" or destination.read_bytes() != contents:
            raise RuntimeError(f"Text copy argument encoding failure was not reported: {status} {stdout} {stderr}")

        require([compiler, "--emit-c", source, generated], "Text copy example emission failed")
        copy_probe = root / "copy-probe.exe"
        require([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root, "-DMEO_REPORT_SAVE_COMMIT", "-o", copy_probe,
                 FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], "Text copy cleanup probe build failed")
        for failure in range(1, 129):
            probe_input = f"{failure}-source.txt"
            (root / probe_input).write_bytes(contents)
            destination.write_text("old", encoding="utf-8")
            status, stdout, stderr = run(copy_probe, [probe_input, destination.name])
            # An allocation for the confirmation can fail after the rename.
            committed = stderr.startswith("save committed\r\n")
            if committed:
                stderr = stderr[len("save committed\r\n"):]
            if destination.read_bytes() != (contents if committed else b"old"):
                raise RuntimeError(f"Incorrect destination at allocation {failure}, committed={committed}")
            if list(root.glob(".meosave-*.tmp")):
                raise RuntimeError(f"Text copy allocation failure {failure} left a temporary file")
            if committed and (status, stdout, stderr) == (0, "Text copied.\r\n", ""):
                break
            if status != 1 or stdout or not re.fullmatch(
                    r"MEO (string allocation|object allocation|native buffer allocation|exception storage) failed\r?\n", stderr):
                raise RuntimeError(f"Text copy allocation failure {failure} was not cleaned up: {status} {stdout} {stderr}")
        else:
            raise RuntimeError("Text copy allocation failure sweep failed")
        if failure == 1:
            raise RuntimeError("Text copy allocation failure sweep did not exercise failures")
        (root / "0-source.txt").write_bytes(contents)
        destination.write_text("old", encoding="utf-8")
        for fault, expression in (
            ("save-rename", r"File error: rename \(code \d+\)\r?\n"),
            ("close", r"File error: close \(code \d+\)\r?\nClose error: code \d+\r?\n"),
        ):
            status, stdout, stderr = run(copy_probe, ["0-source.txt", destination.name], fault)
            if (status != 1 or stdout or not re.fullmatch(expression, stderr)
                    or destination.read_text(encoding="utf-8") != "old"
                    or (fault == "save-rename" and list(root.glob(".meosave-*.tmp")))):
                raise RuntimeError(f"Text copy {fault} failure was not cleaned up: {status} {stdout} {stderr}")
        print(f"PASS text copy CLI and cleanup ({failure - 1} allocation failures)")
        print("PASS CLI stderr, exit statuses, exceptions, finally, example, and allocation failures")


if __name__ == "__main__":
    main()
