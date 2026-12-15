#!/usr/bin/env python3
"""Exercise native header validation and linking."""

import argparse
import os
from pathlib import Path
import tempfile

from test_support import run_command


CASES = (
    ("absent", "#include <stdint.h>", "C header declaration validation failed"),
    ("result", "#include <stdint.h>\ndouble add(int64_t, int64_t);", "C header signature validation failed"),
    ("argument", "#include <stdint.h>\nint64_t add(int64_t, double);", "C header signature validation failed"),
    ("arity", "#include <stdint.h>\nint64_t add(int64_t);", "C header signature validation failed"),
    ("unprototyped", "#include <stdint.h>\nint64_t add();", "must have a fixed-arity prototype"),
    ("variadic", "#include <stdint.h>\nint64_t add(int64_t, ...);", "C header signature validation failed"),
    ("variable", "#include <stdint.h>\nextern int64_t add;", "C header signature validation failed"),
    ("static", "#include <stdint.h>\nstatic int64_t add(int64_t, int64_t);", "C header signature validation failed"),
    ("inline", "#include <stdint.h>\nstatic inline int64_t add(int64_t a, int64_t b) { return a + b; }",
     "C header external linkage validation failed"),
    ("definition", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a + b; }",
     "C header external linkage validation failed"),
    ("macro", "#include <stdint.h>\n#define add(a,b) ((a)+(b))", "C header declaration validation failed"),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-header-tests-") as directory:
        root = Path(directory)
        repository = Path(__file__).resolve().parents[2]
        probe = root / "source-build-probe.exe"
        status, text = run_command(
            [tcc, "-std=c99", "-I", repository / "compiler" / "include",
             "-I", repository / "compiler" / "src" / "driver", "-o", probe,
             repository / "tests" / "fixtures" / "source_build_probe.c",
             repository / "compiler" / "src" / "driver" / "common" / "source_build.c"], root)
        if status:
            raise RuntimeError(f"Could not build source coordination probe: {text}")
        status, text = run_command([probe], root)
        if status:
            raise RuntimeError(f"Source coordination probe failed: {text}")
        if os.name == "nt":
            coff_probe = root / "coff-header-probe.exe"
            status, text = run_command(
                [tcc, "-std=c99", "-I", repository / "compiler" / "src" / "driver",
                 "-o", coff_probe, repository / "tests" / "fixtures" / "windows_coff_header_probe.c",
                 repository / "compiler" / "src" / "driver" / "target" / "windows_x64.c",
                 repository / "compiler" / "src" / "driver" / "native" / "pe-x64" / "native_pe.c",
                 repository / "compiler" / "src" / "driver" / "native" / "archive" / "native_archive.c",
                 repository / "compiler" / "src" / "driver" / "native" / "elf64" / "native_elf_object.c",
                 repository / "compiler" / "src" / "driver" / "native" / "elf64" / "native_header_object.c",
                 repository / "compiler" / "src" / "driver" / "common" / "native_symbols.c"], root)
            if status:
                raise RuntimeError(f"Could not build Windows COFF header probe: {text}")
            status, text = run_command([coff_probe], root)
            if status:
                raise RuntimeError(f"Windows COFF header probe failed: {text}")
            toolchain_probe = root / "toolchain-probe.exe"
            status, text = run_command(
                [tcc, "-std=c99", "-I", repository / "compiler" / "src" / "driver",
                 "-o", toolchain_probe, repository / "tests" / "fixtures" / "windows_toolchain_probe.c",
                 repository / "compiler" / "src" / "driver" / "toolchain" / "tcc_windows.c"], root)
            if status:
                raise RuntimeError(f"Could not build Windows toolchain probe: {text}")
            status, text = run_command([toolchain_probe], root)
            if status:
                raise RuntimeError(f"Windows toolchain probe failed: {text}")
            temp_probe = root / "source-temp-probe.exe"
            status, text = run_command(
                [tcc, "-std=c99", "-I", repository / "compiler" / "src" / "driver",
                 "-o", temp_probe, repository / "tests" / "fixtures" / "windows_source_temp_probe.c"], root)
            if status:
                raise RuntimeError(f"Could not build Windows temporary-file probe: {text}")
            status, text = run_command([temp_probe], root)
            if status:
                raise RuntimeError(f"Windows temporary-file probe failed: {text}")
        nested = root / "headers \u5934"
        nested.mkdir()
        source = root / "program.vo4"
        output = root / "program.c"
        obj = root / "program.o"
        exe = root / ("program.exe" if os.name == "nt" else "program")
        provider = root / "provider.c"
        provider_object = root / "provider.o"
        library = root / "provider.a"
        header = nested / "api.h"
        second_header = nested / "extra.h"
        source.write_text(
            'extern "C" int64 add(int64 v_a, int64 v_b); void main() { unsafe { print(add(1, 2)); } }',
            encoding="utf-8"
        )
        for name, declaration, error in CASES:
            header.write_text(declaration, encoding="utf-8")
            output.write_text("preserve", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Header test '{name}' expected '{error}': {text}")
            if output.read_text(encoding="utf-8") != "preserve":
                raise RuntimeError(f"Header test '{name}' modified the output on failure")

        header.write_text("#include <stdint.h>\nint64_t malloc(int64_t);", encoding="utf-8")
        source.write_text(
            'extern "C" int64 malloc(int64 v_x); void main() { unsafe { print(malloc(1)); } }',
            encoding="utf-8"
        )
        output.write_text("preserve", encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status == 0 or "generated C compile-only validation failed" not in text or output.read_text(encoding="utf-8") != "preserve":
            raise RuntimeError(f"Generated C compile-only failure was not preserved: {text}")

        header.write_text('#include <stdint.h>\n#include "extra.h"\n__declspec(dllimport) int64_t add(int64_t, int64_t);', encoding="utf-8")
        second_header.write_text(
            "#include <stdint.h>\ndouble twice(double);\nfloat half(float);\nint64_t subtract(int64_t, int64_t);\nvoid notify(void);",
            encoding="utf-8"
        )
        source.write_text(
            'extern "C" int64 add(int64 v_a, int64 v_b); extern "C" int64 subtract(int64 v_a, int64 v_b); extern "C" float64 twice(float64 v_x); extern "C" float32 half(float32 v_x); extern "C" void notify(); class Counter { static int64 v_n = 0; static int64 next() { Counter.v_n = Counter.v_n + 1; return Counter.v_n; } } void main() { unsafe { print(add(1, 2)); print(subtract(Counter.next(), Counter.next())); print(twice(2.0)); print(half(3.0)); notify(); } }',
            encoding="utf-8"
        )

        def require(command, error):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{error}: {text}")
            return text

        require([compiler, "--c-header", header, "--emit-c", "--c-header", second_header, source, output],
                "Valid headers failed")
        require([tcc, "-std=c99", "-c", "-o", obj, output], "Generated C did not compile")
        provider.write_text(
            "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a + b; } int64_t subtract(int64_t a, int64_t b) { return a - b; } double twice(double x) { return 2 * x; } float half(float x) { return x / 2; } void notify(void) {}",
            encoding="utf-8"
        )
        require([tcc, "-std=c99", "-c", "-o", provider_object, provider], "Native test object failed")
        require([tcc, "-ar", "rcs", library, provider_object], "Native test archive failed")
        require([tcc, "-o", exe, output, library], "Generated C did not link with a native archive")
        expected = "3\n-1\n4\n1.5"
        text = require([exe], "Generated C execution failed")
        if text != expected:
            raise RuntimeError(f"Generated C produced unexpected output: {text}")
        exe.write_text("previous executable", encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", library, source], "Native executable build failed")
        text = require([exe], "Native executable execution failed")
        if text != expected:
            raise RuntimeError(f"Native executable produced unexpected output: {text}")
        source.write_text("void main() {}", encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", nested / "missing.h", source, output], root)
        if status == 0 or "could not read supplied C header" not in text:
            raise RuntimeError(f"Missing explicitly supplied header was not rejected: {text}")
        print(f"PASS native header validation ({len(CASES)} rejection cases)")


if __name__ == "__main__":
    main()
