#!/usr/bin/env python3
"""Exercise filesystem removal, rename, and failure cleanup."""

import argparse
import os
from pathlib import Path
import re
import shutil
import tempfile

from test_support import run_command


FIXTURES = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    env = os.environ.copy()
    env.pop("VO4_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-removal-tests-") as directory:
        root = Path(directory)
        source = root / "app" / "main.vo4"
        source.parent.mkdir()
        output = root / "program.c"
        probe_index = 0

        def build(program):
            nonlocal probe_index
            probe = root / f"probe-{probe_index}.exe"
            probe_index += 1
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root, env)
            if status:
                raise RuntimeError(f"Removal emission failed: {text}")
            status, text = run_command(
                [cc, "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                 FIXTURES / "filesystem_probe.c"], root, env
            )
            if status:
                raise RuntimeError(f"Removal probe build failed: {text}")
            return probe

        def reset_files():
            test = root / "test"
            if test.exists():
                shutil.rmtree(test)
            test.mkdir()
            (test / "source.txt").write_text("source", encoding="utf-8")
            (test / "existing.txt").write_text("keep", encoding="utf-8")

        probe = build(r"""
module app; import std.console { print }; import builtin.filesystem as fs;
void main() {
    try { fs.rename("test\\source.txt", "test\\existing.txt"); }
    catch (fs.FileError v_exists) { print(v_exists.v_operation); }
    print(fs.info("test\\source.txt").v_exists);
    NativeBuffer s_bytes = new NativeBuffer(4);
    fs.readAt("test\\existing.txt", s_bytes, 0);
    print(s_bytes[0] == 107);
    try { fs.removeDirectory("test"); }
    catch (fs.FileError v_nonempty) { print(v_nonempty.v_operation); }
    fs.rename("test\\source.txt", "test\\moved.txt");
    print(fs.info("test\\moved.txt").v_exists);
    fs.removeFile("test\\moved.txt");
    fs.removeFile("test\\existing.txt");
    fs.removeDirectory("test");
    print(fs.info("test").v_exists);
    try { fs.removeFile("test\\missing.txt"); }
    catch (fs.FileError v_missing) { print(v_missing.v_operation); }
}
""")
        expected = "rename\ntrue\ntrue\nrmdir\ntrue\nfalse\nremove"
        for failure in range(513):
            reset_files()
            status, text = run_command([probe, *([failure] if failure else [])], root, env)
            if status == 0:
                if text != expected:
                    raise RuntimeError(f"Unexpected removal output: {text}")
                if failure:
                    break
            elif status != 1 or not re.search(r"VO4 .*(allocation|storage).*failed", text):
                raise RuntimeError(f"Removal allocation failure {failure} was not cleaned up: {text}")
        else:
            raise RuntimeError(f"Removal allocation sweep exceeded its limit: {text}")

        probe = build(r"""
module app; import std.console { print }; import builtin.filesystem as fs;
void main() {
    try { fs.removeFile("test\\source.txt"); }
    catch (fs.FileError v_remove) { print(v_remove.v_operation); print(v_remove.v_code); }
    try { fs.removeDirectory("test"); }
    catch (fs.FileError v_directory) { print(v_directory.v_operation); print(v_directory.v_code); }
    try { fs.rename("test\\existing.txt", "test\\new.txt"); }
    catch (fs.FileError v_rename) { print(v_rename.v_operation); print(v_rename.v_code); }
}
""")
        for fault, expected in (
            ("remove", "remove\n5\nrmdir\n145"),
            ("rmdir", "rmdir\n5"),
            ("rename", "rmdir\n145\nrename\n5"),
        ):
            reset_files()
            fault_env = dict(env, VO4_FS_FAULT=fault)
            status, text = run_command([probe], root, fault_env)
            if status or text != expected:
                raise RuntimeError(f"Removal fault {fault} failed: {text}")

        probe = build("""\
module app; import std.console { print }; import builtin.filesystem { createFile, rename, removeFile, info };
void main() {
    createFile("caf\u00e9.txt");
    rename("caf\u00e9.txt", "moved.txt");
    print(info("moved.txt").v_exists);
    removeFile("moved.txt");
}
""")
        status, text = run_command([probe], root, env)
        if status or text != "true":
            raise RuntimeError(f"Unicode rename failed: {text}")
        print("PASS filesystem removal, rename, and cleanup")


if __name__ == "__main__":
    main()
