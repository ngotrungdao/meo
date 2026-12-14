#!/usr/bin/env python3
"""Exercise Linux filesystem operations and allocation/descriptor cleanup."""

import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    data = json.loads((FIXTURES / "filesystem_read_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="vo4-linux-filesystem-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, output, probe = app / "main.vo4", root / "program.c", root / "probe"

        def run(command, expected=None, status=0, fault=None):
            env = os.environ.copy()
            env.pop("VO4_FS_FAULT", None)
            if fault:
                env["VO4_FS_FAULT"] = fault
            env["VO4_TCC"] = str(tcc)
            result = subprocess.run([str(value) for value in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode != status or (expected is not None and
                                               result.stdout.rstrip("\r\n") != expected):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        def build(program):
            source.write_text(program, encoding="utf-8")
            run([compiler, "--emit-c", source, output])
            run([tcc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                 FIXTURES / "linux_filesystem_probe.c", "-lm"])

        for name, contents in (
            ("data.txt", b"abcde"), ("café.txt", b"z"), ("empty.txt", b""),
            ("utf8.txt", b"caf\xc3\xa9!"), ("utf8-edge.txt", b"x" * 4095 + b"\xf0\x9f\x98\x80"),
            ("nul.txt", b"a\x00b"), ("bad.txt", b"\xc0\xaf"), ("truncated.txt", b"\xf0\x9f\x98"),
            ("large.txt", b"x" * 9000),
        ):
            (root / name).write_bytes(contents)
        for name, contents in (
            ("filesystem", "module filesystem; public int64 value() { return 42; }"),
            ("builtin", "module builtin; public int64 value() { return 1; }"),
        ):
            (root / name).mkdir()
            (root / name / "main.vo4").write_text(contents, encoding="utf-8")

        build(data["program"])
        run([probe], data["expected"])
        build(data["textProgram"])
        run([probe], data["expectedText"])
        run([probe], data["expectedText"], fault="short-read")
        run([probe], data["expectedText"], fault="interrupted")
        direct = root / "direct"
        run([tcc, "-std=c99", "-DVO4_FS_DIRECT_PROBE", "-I", root, "-o", direct,
             FIXTURES / "linux_filesystem_probe.c", "-lm"])
        run([direct], "")

        build("""\
module app; import builtin.filesystem as fs;
void main() {
    fs.createFile("binary.dat");
    NativeBuffer s_bytes = new NativeBuffer(3);
    s_bytes[0] = 0; s_bytes[1] = 255; s_bytes[2] = 65;
    print(fs.writeAt("binary.dat", s_bytes, 3, 0));
    print(fs.info("binary.dat").v_size);
    fs.truncateFile("binary.dat", 2);
    print(fs.readAt("binary.dat", s_bytes, 0));
    print(s_bytes[1]);
    fs.writeText("café.txt", "café!");
    print(fs.readText("café.txt"));
    print(fs.info("missing").v_exists);
    print(fs.info(".").v_kind == fs.PathKind.Directory);
    try { fs.createFile("binary.dat"); } catch (fs.FileError v_exists) { print(v_exists.v_operation); }
    try { fs.writeAt("binary.dat", s_bytes, 4, 0); } catch (fs.FileError v_length) { print(v_length.v_operation); }
    try { fs.writeAt("binary.dat", s_bytes, 1, 9223372036854775807); } catch (fs.FileError v_range) { print(v_range.v_operation); }
    try { fs.truncateFile("binary.dat", -1); } catch (fs.FileError v_negative) { print(v_negative.v_operation); }
    try { fs.writeText(".", "x"); } catch (fs.FileError v_directory) { print(v_directory.v_operation); }
}
""")
        run([probe], "3\n3\n2\n255\ncafé!\nfalse\ntrue\nopen\nlength\nrange\nlength\ntype")
        if (root / "binary.dat").read_bytes() != b"\x00\xff":
            raise RuntimeError("Binary write or truncation produced incorrect bytes")

        build("""\
module app; import builtin.filesystem as fs;
void main() {
    try { print(fs.readText("large.txt").byteLength()); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
""")
        run([probe], "9000")
        run([probe], "read\n5\ntrue\n5", fault="read-close")
        run([probe], "close\n5\ntrue\n5", fault="close")
        run([probe], "open\n13\nfalse\n0", fault="open")
        sweep_env = os.environ.copy()
        sweep_env.pop("VO4_FS_FAULT", None)
        for failure in range(1, 128):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=sweep_env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout.rstrip("\r\n") == "9000":
                if failure == 1:
                    raise RuntimeError("Filesystem allocation sweep exercised no failures")
                break
            if result.returncode != 1 or not re.search(
                    r"VO4 (string allocation|object allocation|exception storage) failed", result.stderr):
                raise RuntimeError(f"Allocation failure {failure} leaked or failed unexpectedly:\n"
                                   f"{result.stdout}{result.stderr}")
        else:
            raise RuntimeError("Filesystem allocation sweep exceeded its limit")
        failure_count = failure - 1

        build("""\
module app; import builtin.filesystem as fs;
void main() {
    try { fs.writeText("written.txt", "abc"); print("ok"); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
""")
        for fault in ("short-write", "interrupted-write"):
            run([probe], "ok", fault=fault)
            if (root / "written.txt").read_bytes() != b"abc":
                raise RuntimeError(f"Text write did not recover from {fault}")
        for fault, expected in (
            ("write-close", "write\n5\ntrue\n5"),
            ("type-close", "type\n5\ntrue\n5"),
            ("zero-write", "write\n5\nfalse\n0"),
            ("truncate", "write\n13\nfalse\n0"),
        ):
            run([probe], expected, fault=fault)
        run([compiler, source])
        run([source.with_suffix("")], "ok")

        os.mkfifo(root / "fifo")
        (root / "dangling").symlink_to(root / "does-not-exist")
        build("""\
module app; import builtin.filesystem as fs;
void main() {
    NativeBuffer s_bytes = new NativeBuffer(1);
    try { fs.readAt("fifo", s_bytes, 0); }
    catch (fs.FileError v_read) { print(v_read.v_operation); }
    try { fs.writeText("fifo", "x"); }
    catch (fs.FileError v_write) { print(v_write.v_operation); }
    print(fs.info("fifo").v_kind == fs.PathKind.Other);
    print(fs.info("dangling").v_exists);
}
""")
        run([probe], "type\nopen\ntrue\nfalse")
        print(f"PASS Linux filesystem reads, writes, metadata, errors, and {failure_count} allocation failures")


if __name__ == "__main__":
    main()
