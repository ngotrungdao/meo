#!/usr/bin/env python3
"""Verify filesystem metadata, directory operations, and failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import tempfile

from tests.support.test_support import run_command, sweep_file_allocations


FIXTURES = TESTS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "stdlib/filesystem/filesystem_directory_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-directory-tests-") as directory:
        root = Path(directory)
        source, output = root / "app" / "main.meo", root / "program.c"
        source.parent.mkdir()
        contents = root / "contents"
        contents.mkdir()
        (root / "empty").mkdir()
        for path, text in ((root / "existing.bin", "abc"), (contents / "alpha.txt", "a"),
                           (contents / "beta.txt", "b")):
            path.write_text(text, encoding="utf-8")
        probe_index = 0

        def build(program):
            nonlocal probe_index
            probe = root / f"probe-{probe_index}.exe"
            probe_index += 1
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status:
                raise RuntimeError(f"Filesystem directory emission failed: {text}")
            status, text = run_command(
                [cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", probe,
                 FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Filesystem directory probe build failed: {text}")
            return probe

        def expect(probe, expected, fault=""):
            child_env = dict(env)
            if fault:
                child_env["MEO_FS_FAULT"] = fault
            status, text = run_command([probe], root, child_env)
            if status or text != expected:
                raise RuntimeError(f"Filesystem directory probe failed (expected {expected}): {text}")

        probe = build((FIXTURES / "stdlib/filesystem/runtime/filesystem_metadata.meo").read_text(encoding="utf-8"))
        expect(probe, "true\ntrue\ntrue\n3\ntrue\ntrue\n-1\ntrue\ntrue\n-1")
        sweep_file_allocations(probe, root, env)
        probe = build(data["program"])
        expect(probe, "ok\n2\nfalse\ntrue\ntrue")
        for fault, expected in (
            ("list-open", "list\n5\nfalse\n0"),
            ("list-next", "list\n5\nfalse\n0"),
            ("list-next-close", "list\n5\ntrue\n6"),
            ("list-close", "close\n6\ntrue\n6"),
            ("encoding", "encoding\n1113\nfalse\n0"),
            ("encoding-close", "encoding\n1113\ntrue\n6"),
        ):
            expect(probe, expected + "\n1\ntrue\nfalse\nfalse", fault)
        for fault in ("", "list-next-close"):
            child_env = dict(env)
            if fault:
                child_env["MEO_FS_FAULT"] = fault
            sweep_file_allocations(probe, root, child_env)
        probe = build(data["limits"])
        expect(probe, "limit\n1\ntrue\nlimit\ntrue\nlength\n0\nmkdir\nmkdir\nmkdir\ntrue")
        probe = build(data["iteration"])
        status, text = run_command([probe], root, env)
        if status != 1 or text != "MEO cannot structurally modify a list during iteration":
            raise RuntimeError(f"Directory iteration mutation was not rejected: {text}")
        probe = build(data["argumentOrder"])
        expect(probe, "1\n2\n3\n4\ntrue")
        probe = build(data["metadataFault"])
        for fault, expected in (
            ("open", "open\n5\nfalse\n0"), ("type", "type\n5\nfalse\n0"),
            ("type-close", "type\n5\ntrue\n6"), ("info", "metadata\n5\nfalse\n0"),
            ("oversize", "metadata\n534\nfalse\n0"), ("nonseekable", "true"),
            ("close", "close\n6\ntrue\n6"),
        ):
            expect(probe, expected, fault)
        unicode_name = "caf\u00e9"
        (root / unicode_name).write_text("x", encoding="utf-8")
        probe = build(data["unicodeProgram"].replace("UNICODE", unicode_name))
        expect(probe, "true\n1\ntrue")
        for call in (
            'fs.listDirectory("contents", 1, 2, 20)',
            'fs.listDirectory("contents", numbers, 2, 20)',
            'fs.listDirectory("contents", namesOwner, -1, "bad")',
            "fs.info(1, null)", 'fs.info("file")', "fs.createDirectory()",
        ):
            source.write_text(
                "module app; import std.filesystem as fs; void main() { "
                "own List<string> namesOwner = new List<string>(); own List<int64> numbers = new List<int64>(); "
                + call + "; }", encoding="utf-8"
            )
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0:
                raise RuntimeError(f"Invalid filesystem call was accepted: {call}: {text}")
        package = root / "package"
        package_app = package / "src" / "app"
        package_app.mkdir(parents=True)
        (package / "meo.toml").write_text("[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package_app / "main.meo").write_text("""\
module app; import std.console { print }; import std.filesystem { kind, listDirectory, PathKind };
void main() {
    own List<string> namesOwner = new List<string>();
    weak List<string> namesView = &namesOwner;
    listDirectory("contents", namesView, 2, 17);
    print(namesOwner.count()); print(kind("contents") == PathKind.Directory);
}
""", encoding="utf-8")
        status, text = run_command([compiler, "build"], package, env)
        if status:
            raise RuntimeError(f"Filesystem directory package build failed: {text}")
        status, text = run_command([package / "build" / "app.exe"], root, env)
        if status or text != "2\ntrue":
            raise RuntimeError(f"Filesystem directory package failed: {text}")
        print("PASS filesystem metadata, directories, failures, and cleanup")


if __name__ == "__main__":
    main()
