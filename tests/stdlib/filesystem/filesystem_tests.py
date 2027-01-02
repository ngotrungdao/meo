#!/usr/bin/env python3
"""Verify bounded binary and UTF-8 reads and their failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
from contextlib import nullcontext
import json
import os
import re
import shutil
import tempfile

from tests.support.test_support import allocation_sites, run_command


FIXTURES = TESTS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "stdlib/filesystem/filesystem_read_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-tests-") as directory:
        root = Path(directory)
        source = root / "app" / "main.meo"
        source.parent.mkdir()
        build_number = 0

        def build(program, direct=False):
            nonlocal build_number
            build_number += 1
            include = root / f"build-{build_number}"
            include.mkdir()
            output, probe = include / "program.c", root / f"probe-{build_number}.exe"
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status:
                raise RuntimeError(f"Filesystem emission failed: {text}")
            status, text = run_command(
                [cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", include, "-o", probe,
                 FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Filesystem probe build failed: {text}")
            if direct:
                direct_probe = root / "direct.exe"
                status, text = run_command(
                    [cc, "-DMEO_FS_DIRECT_PROBE", "-I", include, "-o", direct_probe,
                     FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], root, env
                )
                if status:
                    raise RuntimeError(f"Filesystem input probe build failed: {text}")
            return output, probe

        def execute(probe, expected, fault=None):
            child_env = dict(env)
            if fault:
                child_env["MEO_FS_FAULT"] = fault
            status, text = run_command([probe], root, child_env)
            if status or text != expected:
                raise RuntimeError(f"Filesystem probe failed ({fault}): {text}")

        def sweep(probe, label, expression, fault=None, *, require_close=False, isolated=False):
            child_env = dict(env, MEO_FS_FAULT=fault) if fault else env
            sites = allocation_sites(probe, root, child_env)
            for mode in ("single", "repeat"):
                saw_close = False
                for failure in sites:
                    # The callable case can stop after any committed filesystem change.
                    workdir = tempfile.TemporaryDirectory(dir=root) if isolated else nullcontext(root)
                    with workdir as cwd:
                        status, text = run_command([probe, failure, mode], cwd, child_env)
                        if status != 1 or not re.search(expression, text):
                            raise RuntimeError(f"{label} {mode} failure {failure} was not cleaned up: {text}")
                        if isolated and any(Path(cwd).rglob(".meosave-*.tmp")):
                            raise RuntimeError(f"Staged save left a temporary at {mode} failure {failure}")
                        saw_close |= "MEO native resource release failed" in text
                if require_close and not saw_close:
                    raise RuntimeError(f"{mode} read cleanup did not report the injected close failure")
            print(f"PASS {label}, {len(sites)} single and persistent fault positions", flush=True)

        (root / "data.txt").write_text("abcde", encoding="utf-8")
        (root / data["unicodeName"]).write_text("z", encoding="utf-8")
        user_module, user_builtin = root / "filesystem", root / "user_builtin"
        user_module.mkdir()
        user_builtin.mkdir()
        (user_module / "main.meo").write_text(
            "module filesystem; import std.filesystem as built; public exception FileError { int64 valueData; } public int64 value() { return 42; }",
            encoding="utf-8"
        )
        (user_builtin / "main.meo").write_text(
            "module user_builtin; public int64 value() { return 1; }", encoding="utf-8"
        )
        allocation_error = r"MEO (object allocation|native buffer allocation|string allocation|exception storage) failed"
        output, probe = build((FIXTURES / "stdlib/filesystem/runtime/filesystem_callables.meo").read_text(encoding="utf-8"))
        execute(probe, "hello\nhello\n2\nsaved\nopen")
        sweep(probe, "callables", allocation_error, isolated=True)
        _, probe = build((FIXTURES / "stdlib/filesystem/runtime/filesystem_binary.meo").read_text(encoding="utf-8"))
        execute(probe, "255\nlength\npath\n2\n255")
        # Direct and callable reads must agree on primary and secondary failures.
        _, probe = build((FIXTURES / "stdlib/filesystem/runtime/filesystem_adapter_errors.meo").read_text(encoding="utf-8"))
        for fault, fields in (("read-close", "read:5:true:6"), ("close", "close:6:true:6")):
            execute(probe, "\n".join([fields] * 3), fault)
        sweep(probe, "callable read and close errors", allocation_error, "read-close")
        output, probe = build(data["program"], direct=True)
        execute(probe, data["expected"])
        status, text = run_command([root / "direct.exe"], root, env)
        if status:
            raise RuntimeError(f"Filesystem input probe failed: {text}")
        sweep(probe, "binary reads", allocation_error)
        output, probe = build(data["faultProgram"])
        for fault in data["faults"]:
            execute(probe, fault["Output"], fault["Name"])
        sweep(probe, "binary read and close errors", allocation_error, "read-close")
        package = root / "package"
        for name in ("app", "filesystem", "user_builtin"):
            (package / "src" / name).mkdir(parents=True)
        (package / "meo.toml").write_text("[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package / "src" / "app" / "main.meo").write_text(data["program"], encoding="utf-8")
        shutil.copyfile(user_module / "main.meo", package / "src" / "filesystem" / "main.meo")
        shutil.copyfile(user_builtin / "main.meo", package / "src" / "user_builtin" / "main.meo")
        status, text = run_command([compiler, "build"], package, env)
        if status:
            raise RuntimeError(f"Filesystem package build failed: {text}")
        execute(package / "build" / "app.exe", data["expected"])
        output, probe = build(data["selections"])
        execute(probe, "1\nopen")
        output, probe = build('module app; import std.console { print }; import std.filesystem; void main() { own NativeBuffer buffer = new NativeBuffer(1); print(filesystem.readAt("data.txt", buffer, 0)); }')
        execute(probe, "1")
        for case in data["rejections"]:
            source.write_text(
                "module app; import std.filesystem as fs; void main() { own NativeBuffer buffer = new NativeBuffer(1); "
                + case["Call"] + "; }", encoding="utf-8"
            )
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"Filesystem invalid call was not rejected ({case['Error']}): {text}")
        for name, contents in (
            ("empty.txt", b""), ("utf8.txt", b"caf\xc3\xa9!"), ("utf8-edge.txt", b"x" * 4095 + b"\xf0\x9f\x98\x80"),
            ("nul.txt", b"a\x00b"), ("bad.txt", b"\xc0\xaf"), ("truncated.txt", b"\xf0\x9f\x98"),
            ("large.txt", b"x" * 9000),
        ):
            (root / name).write_bytes(contents)
        output, probe = build(data["textProgram"])
        execute(probe, data["expectedText"])
        execute(probe, data["expectedText"], "short-read")
        sweep(probe, "text reads", allocation_error)
        output, probe = build(data["textFaultProgram"])
        for fault in data["textFaults"]:
            execute(probe, fault["Output"], fault["Name"])
        sweep(probe, "partial text read error", allocation_error, "read-after-first")
        sweep(probe, "text close error", allocation_error, "close", require_close=True)
        output, probe = build(data["textSelections"])
        execute(probe, "abcde\nabcde\nopen")
        output, probe = build(data["closeErrors"])
        execute(probe, "encoding\ntrue\n6\nlimit\ntrue\n6", "close")
        for call, error in (
            ('fs.readText("data.txt", "bad")', "expected int64"), ("fs.readText()", "too few arguments"),
            ('fs.readText("data.txt", 1, 2)', "too many arguments"),
        ):
            source.write_text("module app; import std.filesystem as fs; void main() { " + call + "; }",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0 or error not in text:
                raise RuntimeError(f"Text read invalid call was not rejected ({error}): {text}")
        print("PASS filesystem bounded binary and UTF-8 reads, failures, and cleanup")


if __name__ == "__main__":
    main()
