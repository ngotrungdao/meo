#!/usr/bin/env python3
"""Verify staged text saves, fault handling, and temporary-file cleanup."""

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
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    data = json.loads((FIXTURES / "filesystem_save_cases.json").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.pop("VO4_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-save-tests-") as directory:
        root = Path(directory)
        source, target = root / "app" / "main.vo4", root / "target.txt"
        source.parent.mkdir()
        nested = root / "nested"
        nested.mkdir()
        build_number = 0

        def build(program):
            nonlocal build_number
            build_number += 1
            include_dir = root / f"build-{build_number}"
            include_dir.mkdir()
            output, probe = include_dir / "program.c", root / f"probe-{build_number}.exe"
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status:
                raise RuntimeError(f"Save text emission failed: {text}")
            status, text = run_command(
                [tcc, "-DVO4_RUNTIME_VALIDATE", "-I", include_dir, "-o", probe,
                 FIXTURES / "filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Save text probe build failed: {text}")
            return probe

        def reset():
            target.write_text("old", encoding="utf-8")

        def check_target(expected):
            actual = target.read_text(encoding="utf-8")
            if actual != expected:
                raise RuntimeError(f"Save target was '{actual}', expected '{expected}'")

        def save_temps():
            return [path for folder in (root, nested) for path in folder.glob(".vo4save-*.tmp") if path.is_file()]

        def no_temps():
            temps = save_temps()
            if temps:
                raise RuntimeError(f"Save left temporary files: {temps}")

        (root / "nul-source.txt").write_bytes(b"a\x00b")
        (root / "bom-source.txt").write_bytes(b"\xef\xbb\xbfa")
        (root / "large-source.txt").write_text("x" * 9000, encoding="utf-8")
        probe = build(data["program"])
        reset()
        status, text = run_command([probe], root, env)
        if status or text != data["expected"]:
            raise RuntimeError(f"Save text probe failed: {text}")
        no_temps()
        if ((root / "nul-copy.txt").read_bytes() != b"a\x00b"
                or (root / "bom-copy.txt").read_bytes() != b"\xef\xbb\xbfa"
                or (root / "caf\u00e9.txt").read_bytes() != "caf\u00e9!".encode("utf-8")
                or (root / "wrong.txt").exists()):
            raise RuntimeError("Save did not preserve the bytes or evaluated path")
        for failure in range(1, 161):
            reset()
            status, text = run_command([probe, failure], root, env)
            if status == 0 and text == data["expected"]:
                break
            if status != 1 or not re.search(r"VO4 (string allocation|exception storage) failed", text):
                raise RuntimeError(f"Save allocation failure {failure} was not cleaned up: {text}")
            no_temps()
        else:
            raise RuntimeError("Save allocation sweep exceeded its limit")
        probe = build(data["faultProgram"])
        for fault, expected, contents in (
            ("open", "open\n5\nfalse\n0", "old"), ("save-platform", "platform\n120\nfalse\n0", "old"),
            ("save-collision", "ok", "new"), ("save-collision-exhaust", "open\n80\nfalse\n0", "old"),
            ("type-close", "type\n5\ntrue\n6", "old"), ("info", "type\n5\nfalse\n0", "old"),
            ("write", "write\n5\nfalse\n0", "old"), ("write-close", "write\n5\ntrue\n6", "old"),
            ("zero-write", "write\n29\nfalse\n0", "old"), ("short-write", "ok", "new"),
            ("save-rename", "rename\n5\nfalse\n0", "old"),
            ("save-rename-close", "rename\n5\ntrue\n6", "old"), ("close", "close\n6\ntrue\n6", "new"),
        ):
            reset()
            status, text = run_command([probe], root, dict(env, VO4_FS_FAULT=fault))
            if status or text != expected:
                raise RuntimeError(f"Save {fault} failure was incorrect: {text}")
            check_target(contents)
            no_temps()
        for failure in range(1, 65):
            reset()
            status, text = run_command([probe, failure], root, dict(env, VO4_FS_FAULT="save-rename"))
            if status == 0 and text == "rename\n5\nfalse\n0":
                break
            if status != 1 or not re.search(r"VO4 (string allocation|exception storage) failed", text):
                raise RuntimeError(f"Save error allocation failure {failure} leaked: {text}")
            check_target("old")
            no_temps()
        else:
            raise RuntimeError("Save error allocation sweep exceeded its limit")
        reset()
        with target.open("rb"):
            status, text = run_command([probe], root, env)
            if status or not text.startswith("rename\n"):
                raise RuntimeError(f"Save did not report the locked destination: {text}")
        check_target("old")
        no_temps()
        reset()
        status, text = run_command([probe], root, dict(env, VO4_FS_FAULT="save-rename-cleanup"))
        if status or "VO4 save cleanup failed: 5; temporary file " not in text or "rename\n5\nfalse\n0" not in text:
            raise RuntimeError(f"Save cleanup failure was not reported: {text}")
        check_target("old")
        temps = save_temps()
        if len(temps) != 1 or temps[0].name not in text:
            raise RuntimeError(f"Save cleanup diagnostic did not identify one temporary file: {temps}")
        temps[0].unlink()
        probe = build(data["defaultProgram"])
        status, text = run_command([probe], root, dict(env, VO4_FS_FAULT="save-rename"))
        if status or text != "rename" or (nested / "inside.txt").read_text(encoding="utf-8") != "nested":
            raise RuntimeError(f"Nested save failure changed the destination: {text}")
        no_temps()
        status, text = run_command([probe], root, env)
        if status or text or (nested / "inside.txt").read_text(encoding="utf-8") != "default":
            raise RuntimeError(f"Default save import failed: {text}")
        no_temps()
        for call, error in (
            ('fs.saveText("target.txt", 1)', "expected string"),
            ('fs.saveText(1, "text")', "expected string"),
            ('fs.saveText("target.txt")', "too few arguments"),
            ('fs.saveText("target.txt", "text", 1)', "too many arguments"),
        ):
            source.write_text("module app; import builtin.filesystem as fs; void main() { " + call + "; }",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, root / "rejected.c"], root, env)
            if status == 0 or error not in text:
                raise RuntimeError(f"Invalid save call was not rejected ({error}): {text}")
        print("PASS filesystem staged text saves, failure handling, and cleanup")


if __name__ == "__main__":
    main()
