#!/usr/bin/env python3
"""Verify Linux emit-only native header validation and cleanup."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import subprocess
import sys
import tempfile

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    args = parser.parse_args()
    compiler, clang, cc = args.compiler.resolve(), args.clang.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-linux-native-headers-") as directory:
        root = Path(directory)
        tmp = root / "temp"
        tmp.mkdir()
        nested = root / "headers café"
        nested.mkdir()
        header, other = nested / "api.h", nested / "extra.h"
        source, output = root / "program.meo", root / "program.c"
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        env = dict(os.environ, MEO_CLANG=str(clang), TMPDIR=str(tmp))

        def run(*arguments, status=0, contains=None, environment=env):
            result = subprocess.run([str(x) for x in arguments], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=60)
            combined = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in combined) or "LeakSanitizer" in combined:
                raise RuntimeError(f"{arguments}: exit {result.returncode}\n{combined}")
            leftovers = list(tmp.iterdir())
            if leftovers:
                raise RuntimeError(f"Native header validation left temporary files: {leftovers}")
            return result

        command = [compiler, "--emit-c", "--c-header", header, source, output]
        for name, declaration in (
            ("missing", "#include <stdint.h>"),
            ("return", "#include <stdint.h>\ndouble add(int64_t, int64_t);"),
            ("argument", "#include <stdint.h>\nint64_t add(int64_t, double);"),
            ("arity", "#include <stdint.h>\nint64_t add(int64_t);"),
            ("variadic", "#include <stdint.h>\nint64_t add(int64_t, ...);"),
            ("variable", "#include <stdint.h>\nextern int64_t add;"),
            ("static", "#include <stdint.h>\nstatic int64_t add(int64_t, int64_t);"),
            ("inline", "#include <stdint.h>\nstatic inline int64_t add(int64_t a, int64_t b) { return a+b; }"),
            ("definition", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }"),
            ("macro", "#include <stdint.h>\n#define add(a,b) ((a)+(b))"),
        ):
            header.write_text(declaration, encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            run(*command, status=1, contains="C header")
            if output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"{name} header failure modified output")
        header.write_text("#include <stdint.h>\nint64_t add();", encoding="utf-8")
        run(*command, status=1, contains="C header signature validation failed")
        run(compiler, "--emit-c", source, output, status=1, contains="require at least one --c-header")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);", encoding="utf-8")
        run(compiler, "--c-header", header, source, status=1, contains="require explicitly supplied native libraries")
        header.write_text('#include "extra.h"\nint64_t add(int64_t, int64_t);', encoding="utf-8")
        other.write_text("#include <stdint.h>\n", encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", header, "--c-header", other, source, output)
        probe = root / "header-allocation-probe"
        driver = ROOT / "driver"
        run(cc, "-std=c99", "-I", ROOT / "driver", "-o", probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_header_probe.c",
            driver / "toolchain" / "clang_linux.c", driver / "target" / "linux.c",
            driver / "native" / "archive" / "native_archive.c",
            driver / "native" / "elf64" / "native_elf_object.c",
            driver / "native" / "elf64" / "native_linux_origin.c",
            driver / "native" / "elf64" / "native_linux_shared.c")
        succeeded, attempts = map(int, run(probe, header, 0).stdout.split())
        if not succeeded or not attempts:
            raise RuntimeError("Header allocation probe did not exercise a successful validation")
        for failure in range(1, attempts + 1):
            succeeded, _ = map(int, run(probe, header, failure).stdout.split())
            if succeeded:
                raise RuntimeError(f"Header allocation failure {failure} was not propagated")
        provider, executable = root / "provider.c", root / "program"
        provider.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }",
                            encoding="utf-8")
        run(cc, "-std=c99", "-o", executable, output, provider, "-lm")
        if run(executable).stdout != "3\n":
            raise RuntimeError("Validated generated C did not execute correctly")
        source.write_text('extern "C" int64 inspect(const nativebuffer dataValue, c_size_t sizeValue, '
                          'cstring textValue2, c_int numberValue); void main() {}', encoding="utf-8")
        header.write_text("#include <stdint.h>\n#include <stddef.h>\n"
                          "int64_t inspect(const void *, size_t, const char *, int);\n", encoding="utf-8")
        run(*command)
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        header.write_text('#include "extra.h"\nint64_t add(int64_t, int64_t);', encoding="utf-8")
        output.write_text("preserved", encoding="utf-8")
        bad_env = dict(env, MEO_CLANG=str(root / "missing-backend"))
        run(*command, status=1, contains="C header signature validation failed", environment=bad_env)
        if output.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("Missing validation backend modified output")
        bad_env = dict(env, TMPDIR=str(root / "missing-directory"))
        run(*command, status=1, contains="could not prepare C header validation directory", environment=bad_env)
        if output.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("Failed temporary directory creation modified output")
        header.unlink()
        run(*command, status=1, contains="could not read supplied C header")
        print(f"PASS Linux native header validation and {attempts} allocation failures")
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_integer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_integer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_cstring_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_c_integer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_value_tests.py"),
                    "--compiler", str(compiler), "--cc", str(clang)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_nested_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_typed_pointer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    # This fixture compiles and exercises a large scalar/pointer matrix; allow
    # headroom for slow or virtualized Linux filesystems.
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_scalar_pointer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=1200)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/resources/native_resource_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_owned_out_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/resources/native_release_status_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    # This transfer matrix also compiles the library generator and wide-result probes.
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/resources/native_transfer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=1200)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_opaque_pointer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_borrowed_string_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_buffer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_view_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_owner_returns_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_type_capability_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_scratch_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)


if __name__ == "__main__":
    main()
