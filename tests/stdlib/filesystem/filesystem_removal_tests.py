#!/usr/bin/env python3
"""Exercise filesystem removal, rename, and failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import tempfile

from tests.support.test_support import run_command, sweep_file_allocations


FIXTURES = TESTS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="filesystem-removal-tests-") as directory:
        root = Path(directory)
        source = root / "app" / "main.meo"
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
                [cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", probe,
                 FIXTURES / "stdlib/filesystem/providers/filesystem_probe.c"], root, env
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
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    try { fs.rename("test\\source.txt", "test\\existing.txt"); }
    catch (fs.FileError existsValue) { print(existsValue.operationValue); }
    print(fs.exists("test\\source.txt"));
    own NativeBuffer bytesOwner = new NativeBuffer(4);
    weak NativeBuffer bytesView = bytesOwner;
    fs.readAt("test\\existing.txt", bytesView, 0);
    print(bytesOwner[0] == 107);
    try { fs.removeDirectory("test"); }
    catch (fs.FileError nonempty) { print(nonempty.operationValue); }
    fs.rename("test\\source.txt", "test\\moved.txt");
    print(fs.exists("test\\moved.txt"));
    fs.removeFile("test\\moved.txt");
    fs.removeFile("test\\existing.txt");
    fs.removeDirectory("test");
    print(fs.exists("test"));
    try { fs.removeFile("test\\missing.txt"); }
    catch (fs.FileError missingValue) { print(missingValue.operationValue); }
}
""")
        expected = "rename\ntrue\ntrue\nrmdir\ntrue\nfalse\nremove"
        reset_files()
        status, text = run_command([probe], root, env)
        if status or text != expected:
            raise RuntimeError(f"Unexpected removal output: {text}")
        sweep_file_allocations(probe, root, env, reset_files)

        probe = build(r"""
module app; import std.console { print }; import std.filesystem as fs;
void main() {
    try { fs.removeFile("test\\source.txt"); }
    catch (fs.FileError remove) { print(remove.operationValue); print(remove.codeValue); }
    try { fs.removeDirectory("test"); }
    catch (fs.FileError directoryValue) { print(directoryValue.operationValue); print(directoryValue.codeValue); }
    try { fs.rename("test\\existing.txt", "test\\new.txt"); }
    catch (fs.FileError renameValue) { print(renameValue.operationValue); print(renameValue.codeValue); }
}
""")
        for fault, expected in (
            ("remove", "remove\n5\nrmdir\n145"),
            ("rmdir", "rmdir\n5"),
            ("rename", "rmdir\n145\nrename\n5"),
        ):
            reset_files()
            fault_env = dict(env, MEO_FS_FAULT=fault)
            status, text = run_command([probe], root, fault_env)
            if status or text != expected:
                raise RuntimeError(f"Removal fault {fault} failed: {text}")

        probe = build("""\
module app; import std.console { print }; import std.filesystem { createFile, rename, removeFile, exists };
void main() {
    createFile("caf\u00e9.txt");
    rename("caf\u00e9.txt", "moved.txt");
    print(exists("moved.txt"));
    removeFile("moved.txt");
}
""")
        status, text = run_command([probe], root, env)
        if status or text != "true":
            raise RuntimeError(f"Unicode rename failed: {text}")
        print("PASS filesystem removal, rename, and cleanup")


if __name__ == "__main__":
    main()
