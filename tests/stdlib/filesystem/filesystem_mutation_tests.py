#!/usr/bin/env python3
"""Verify filesystem creation, truncation, and cleanup on failure."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import tempfile

from tests.support.test_support import run_command, sweep_file_allocations


FIXTURES = TESTS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "stdlib/filesystem/filesystem_mutation_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-mutation-tests-") as directory:
        root = Path(directory)
        source, output = root / "app" / "main.meo", root / "program.c"
        source.parent.mkdir()
        existing, created, unicode = root / "existing.bin", root / "created.bin", root / "caf\u00e9.bin"
        probe_index = 0

        def reset():
            existing.write_text("abcde", encoding="utf-8")
            for path in (created, unicode):
                if path.exists():
                    path.unlink()

        def build(program):
            nonlocal probe_index
            probe = root / f"probe-{probe_index}.exe"
            probe_index += 1
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status:
                raise RuntimeError(f"Filesystem mutation emission failed: {text}")
            status, text = run_command(
                [cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", probe,
                 FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Filesystem mutation probe build failed: {text}")
            return probe

        def check_existing(expected):
            actual = existing.read_text(encoding="utf-8")
            if actual != expected:
                raise RuntimeError(f"Unexpected existing file contents: {actual}; expected {expected}")

        probe = build(data["program"])
        reset()
        status, text = run_command([probe], root, env)
        if status or text != data["expected"]:
            raise RuntimeError(f"Filesystem mutation probe failed: {text}")
        if any(path.stat().st_size != 0 for path in (existing, created, unicode)):
            raise RuntimeError("Filesystem mutation produced unexpected file sizes")
        sweep_file_allocations(probe, root, env, reset)
        status, text = run_command([compiler, source], root, env)
        if status:
            raise RuntimeError(f"Filesystem mutation executable build failed: {text}")
        reset()
        status, text = run_command([source.parent / "main.exe"], root, env)
        if status or text != data["expected"]:
            raise RuntimeError(f"Filesystem mutation executable failed: {text}")
        probe = build(data["faultProgram"])
        for fault in data["faults"]:
            reset()
            status, text = run_command([probe], root, dict(env, MEO_FS_FAULT=fault["Name"]))
            if status or text != fault["Output"]:
                raise RuntimeError(f"Filesystem {fault['Name']} mutation failure was incorrect: {text}")
            check_existing(fault["File"])
        sweep_file_allocations(probe, root, dict(env, MEO_FS_FAULT="truncate-close"), reset)
        probe = build(data["createFault"])
        for fault, expected, is_created in (
            ("open", "open\n5\nfalse\n0", False), ("type", "type\n5\nfalse\n0", True),
            ("type-close", "type\n5\ntrue\n6", True), ("info", "type\n5\nfalse\n0", True),
            ("close", "close\n6\ntrue\n6", True),
        ):
            reset()
            status, text = run_command([probe], root, dict(env, MEO_FS_FAULT=fault))
            if status or text != expected or created.exists() != is_created:
                raise RuntimeError(f"Filesystem {fault} creation failure was incorrect: {text}")
            check_existing("abcde")
        package = root / "package"
        package_app = package / "src" / "app"
        package_app.mkdir(parents=True)
        (package / "meo.toml").write_text("[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package_app / "main.meo").write_text("""\
module app; import std.console { print }; import std.filesystem { createFile, truncateFile, FileError };
void main() {
    try { createFile("created.bin"); truncateFile("created.bin", 2); print("ok"); }
    catch (FileError errorValue) { print(errorValue.operationValue); }
}
""", encoding="utf-8")
        status, text = run_command([compiler, "build"], package, env)
        if status:
            raise RuntimeError(f"Filesystem mutation package build failed: {text}")
        reset()
        status, text = run_command([package / "build" / "app.exe"], root, env)
        if status or text != "ok" or created.stat().st_size != 2:
            raise RuntimeError(f"Filesystem mutation package failed: {text}")
        for case in data["rejections"]:
            source.write_text(
                "module app; import std.filesystem as fs; void main() { " + case["Call"] + "; }",
                encoding="utf-8"
            )
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"Filesystem invalid mutation was not rejected ({case['Error']}): {text}")
        print("PASS filesystem creation, truncation, failures, and cleanup")


if __name__ == "__main__":
    main()
