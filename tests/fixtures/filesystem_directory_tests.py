#!/usr/bin/env python3
"""Verify filesystem metadata, directory operations, and failure cleanup."""

import argparse
import json
import os
from pathlib import Path
import re
import tempfile

from test_support import run_command


FIXTURES = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "filesystem_directory_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("VO4_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-directory-tests-") as directory:
        root = Path(directory)
        source, output = root / "app" / "main.vo4", root / "program.c"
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
                [cc, "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                 FIXTURES / "filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Filesystem directory probe build failed: {text}")
            return probe

        def expect(probe, expected, fault=""):
            child_env = dict(env)
            if fault:
                child_env["VO4_FS_FAULT"] = fault
            status, text = run_command([probe], root, child_env)
            if status or text != expected:
                raise RuntimeError(f"Filesystem directory probe failed (expected {expected}): {text}")

        probe = build((FIXTURES / "filesystem_metadata.vo4").read_text(encoding="utf-8"))
        expect(probe, "true\ntrue\ntrue\n3\ntrue\ntrue\n-1\ntrue\ntrue\n-1")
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
                child_env["VO4_FS_FAULT"] = fault
            expected = "list\n5\ntrue\n6\n1\ntrue\nfalse\nfalse" if fault else "ok\n2\nfalse\ntrue\ntrue"
            for failure in range(1, 129):
                status, text = run_command([probe, failure], root, child_env)
                if status == 0:
                    if text != expected:
                        raise RuntimeError(f"Unexpected directory sweep output: {text}")
                    break
                if status != 1 or not re.search(r"VO4 .*(allocation|storage).*failed", text):
                    raise RuntimeError(f"Directory allocation failure {failure} was not cleaned up: {text}")
            else:
                raise RuntimeError("Directory allocation sweep exceeded its limit")
        probe = build(data["limits"])
        expect(probe, "limit\n1\ntrue\nlimit\ntrue\nlength\n0\nmkdir\nmkdir\nmkdir\ntrue")
        probe = build(data["iteration"])
        status, text = run_command([probe], root, env)
        if status != 1 or text != "VO4 cannot structurally modify a list during iteration":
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
            'fs.listDirectory("contents", s_numbers, 2, 20)',
            'fs.listDirectory("contents", s_names, -1, "bad")',
            "fs.info(1)", "fs.createDirectory()",
        ):
            source.write_text(
                "module app; import builtin.filesystem as fs; void main() { "
                "List<string> s_names = new List<string>(); List<int64> s_numbers = new List<int64>(); "
                + call + "; }", encoding="utf-8"
            )
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0:
                raise RuntimeError(f"Invalid filesystem call was accepted: {call}: {text}")
        package = root / "package"
        package_app = package / "src" / "app"
        package_app.mkdir(parents=True)
        (package / "vo4.toml").write_text("[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package_app / "main.vo4").write_text("""\
module app; import std.console { print }; import builtin.filesystem { info, listDirectory, PathKind };
void main() {
    List<string> s_names = new List<string>();
    listDirectory("contents", s_names, 2, 17);
    print(s_names.count()); print(info("contents").v_kind == PathKind.Directory);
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
