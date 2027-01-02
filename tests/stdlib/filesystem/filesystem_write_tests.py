#!/usr/bin/env python3
"""Verify binary and text writes, failure handling, and cleanup."""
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
    cases = json.loads((FIXTURES / "stdlib/filesystem/filesystem_write_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-write-tests-") as directory:
        root = Path(directory)
        source = root / "app" / "main.meo"
        source.parent.mkdir()
        data, unicode = root / "write.bin", root / "caf\u00e9.bin"
        build_number = 0

        def reset():
            data.write_text("abcde", encoding="utf-8")
            unicode.write_text("z", encoding="utf-8")

        def build(program):
            nonlocal build_number
            build_number += 1
            include = root / f"build-{build_number}"
            include.mkdir()
            output, probe = include / "program.c", root / f"probe-{build_number}.exe"
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status:
                raise RuntimeError(f"Filesystem write emission failed: {text}")
            status, text = run_command(
                [cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", include, "-o", probe,
                 FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Filesystem write probe build failed: {text}")
            return output, probe

        def check_file(expected):
            actual = data.read_text(encoding="utf-8")
            if actual != expected:
                raise RuntimeError(f"Unexpected file contents: {actual}; expected {expected}")

        def check_extended():
            contents = data.read_bytes()
            if len(contents) != 11 or contents[:7] != b"aXYdeXY" or contents[10] != 88:
                raise RuntimeError("Filesystem extension did not preserve the prefix and requested byte")

        output, probe = build(cases["program"])
        reset()
        status, text = run_command([probe], root, env)
        if status or text != cases["expected"]:
            raise RuntimeError(f"Filesystem write probe failed: {text}")
        check_extended()
        if unicode.read_text(encoding="utf-8") != "X" or (root / "missing-write.bin").exists():
            raise RuntimeError("Filesystem write changed the wrong file or created a missing file")
        sweep_file_allocations(probe, root, env, reset)
        status, text = run_command([compiler, source], root, env)
        if status:
            raise RuntimeError(f"Filesystem source executable build failed: {text}")
        reset()
        status, text = run_command([source.parent / "main.exe"], root, env)
        if status or text != cases["expected"]:
            raise RuntimeError(f"Filesystem source executable failed: {text}")
        check_extended()
        package = root / "package"
        package_app = package / "src" / "app"
        package_app.mkdir(parents=True)
        (package / "meo.toml").write_text("[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package_app / "main.meo").write_text("""\
module app; import std.console { print }; import std.filesystem { writeAt, FileError };
void main() {
    own NativeBuffer buffer = new NativeBuffer(1); weak NativeBuffer bufferView = buffer; buffer[0] = 88;
    try { print(writeAt("write.bin", bufferView, 1, 0)); }
    catch (FileError errorValue) { print(errorValue.operationValue); }
}
""", encoding="utf-8")
        status, text = run_command([compiler, "build"], package, env)
        if status:
            raise RuntimeError(f"Filesystem write package build failed: {text}")
        reset()
        status, text = run_command([package / "build" / "app.exe"], root, env)
        if status or text != "1":
            raise RuntimeError(f"Filesystem write package failed: {text}")
        check_file("Xbcde")
        output, probe = build(cases["faultProgram"])
        for fault in cases["faults"]:
            reset()
            status, text = run_command([probe], root, dict(env, MEO_FS_FAULT=fault["Name"]))
            if status or text != fault["Output"]:
                raise RuntimeError(f"Filesystem {fault['Name']} failure was incorrect: {text}")
            check_file(fault["File"])
        sweep_file_allocations(probe, root, dict(env, MEO_FS_FAULT="write-close"), reset)
        output, probe = build(cases["zeroProgram"])
        for fault, expected in (("write", "0"), ("open", "open"), ("seek", "seek"), ("close", "close")):
            reset()
            status, text = run_command([probe], root, dict(env, MEO_FS_FAULT=fault))
            if status or text != expected:
                raise RuntimeError(f"Zero-length write skipped {fault} handling: {text}")
            check_file("abcde")
        for case in cases["rejections"]:
            source.write_text(
                "module app; import std.filesystem as fs; void main() { own NativeBuffer buffer = new NativeBuffer(1); "
                + case["Call"] + "; }", encoding="utf-8"
            )
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"Filesystem invalid write was not rejected ({case['Error']}): {text}")
        (root / "nul-source.txt").write_bytes(b"a\x00b")
        (root / "bom-source.txt").write_bytes(b"\xef\xbb\xbfa")
        (root / "large-source.txt").write_text("x" * 9000, encoding="utf-8")
        output, probe = build(cases["textProgram"])
        status, text = run_command([probe], root, env)
        if status or text != cases["expectedText"]:
            raise RuntimeError(f"Filesystem text write probe failed: {text}")
        if ((root / "nul-copy.txt").read_bytes() != b"a\x00b"
                or (root / "bom-copy.txt").read_bytes() != b"\xef\xbb\xbfa"
                or unicode.read_bytes() != "caf\u00e9!".encode("utf-8")
                or (root / "wrong.txt").exists()):
            raise RuntimeError("Filesystem text write did not preserve the bytes or evaluated path")
        sweep_file_allocations(probe, root, env)
        output, probe = build(cases["textFaultProgram"])
        for fault, expected, contents in (
            ("open", "open\n5\nfalse\n0", "abcde"), ("type-close", "type\n5\ntrue\n6", ""),
            ("info", "type\n5\nfalse\n0", ""), ("write", "write\n5\nfalse\n0", "X"),
            ("write-close", "write\n5\ntrue\n6", "X"), ("close", "close\n6\ntrue\n6", "XYZ"),
            ("short-write", "ok", "XYZ"), ("zero-write", "write\n29\nfalse\n0", ""),
        ):
            reset()
            status, text = run_command([probe], root, dict(env, MEO_FS_FAULT=fault))
            if status or text != expected:
                raise RuntimeError(f"Filesystem text write {fault} failure was incorrect: {text}")
            check_file(contents)
        sweep_file_allocations(probe, root, dict(env, MEO_FS_FAULT="write-close"), reset)
        output, probe = build(cases["emptyTextProgram"])
        for fault, expected, contents in (
            ("write", "ok", ""), ("open", "open", "abcde"), ("close", "close", ""),
        ):
            reset()
            status, text = run_command([probe], root, dict(env, MEO_FS_FAULT=fault))
            if status or text != expected:
                raise RuntimeError(f"Empty text write skipped {fault} handling: {text}")
            check_file(contents)
        for call, error in (
            ('fs.writeText("write.bin", 1)', "expected string"), ('fs.writeText(1, "text")', "expected string"),
            ('fs.writeText("write.bin")', "too few arguments"),
            ('fs.writeText("write.bin", "text", 1)', "too many arguments"),
        ):
            source.write_text("module app; import std.filesystem as fs; void main() { " + call + "; }",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status == 0 or error not in text:
                raise RuntimeError(f"Filesystem invalid text write was not rejected ({error}): {text}")
        print("PASS filesystem binary and text writes, failures, and cleanup")


if __name__ == "__main__":
    main()
