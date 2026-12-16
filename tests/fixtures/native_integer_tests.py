#!/usr/bin/env python3
"""Exercise native integer ABI boundaries and failure cleanup."""

import argparse
import os
from pathlib import Path
import tempfile

from test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = Path(__file__).resolve().parent
DECLARATIONS = """\
extern "C" c_int native_int(c_int v_value);
extern "C" c_size_t native_size(c_size_t v_value);
extern "C" c_int native_combine(c_int v_left, c_size_t v_right);
extern "C" void native_guard(cstring v_text, c_int v_number, c_size_t v_size);
extern "C" c_size_t native_overflow();
"""
HEADER = """\
#include <stddef.h>
int native_int(int);
size_t native_size(size_t);
int native_combine(int, size_t);
void native_guard(const char *, int, size_t);
size_t native_overflow(void);
"""
PROVIDER = """\
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static void mark(void) {
    FILE *file = fopen("calls", "ab");
    if (!file) abort();
    fputc('x', file);
    fclose(file);
}
int native_int(int value) { return value; }
size_t native_size(size_t value) { return value; }
int native_combine(int left, size_t right) { return left + (int)right; }
void native_guard(const char *text, int number, size_t size) {
    (void)text; (void)number; (void)size;
    mark();
}
size_t native_overflow(void) { mark(); return SIZE_MAX; }
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None

    with tempfile.TemporaryDirectory(prefix="native-integer-tests-") as directory:
        root = Path(directory)
        source, output = root / "program.vo4", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, marker = root / "api.o", root / "api.a", root / "calls"

        def require_cc(arguments):
            status, text = run_command([cc, *arguments], root)
            if status:
                raise RuntimeError(f"C compiler integer fixture failed: {text}")

        def emit(program, message):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status:
                raise RuntimeError(f"{message}: {text}")

        def build_probe(name):
            probe = root / name
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                         include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                require_cc(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                             FIXTURES / "allocation_probe.c", archive])
            return probe

        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            require_cc(["-c", "-o", obj, provider])
            status, text = run_command([ar, "rcs", archive, obj], root)
            if status:
                raise RuntimeError(f"Native integer archive failed: {text}")
        emit(DECLARATIONS + """\
T identity<T : value>(T v_value) { return v_value; }
int64 ordered(int64 v_value) { print(v_value); return v_value; }
void main() {
    unsafe {
        print(native_int(-2147483648));
        print(native_int(2147483647));
        print(native_int(-1) + 2);
        print(native_size(0));
        print(native_size(9223372036854775807));
        print(identity(native_size(41)) + 1);
        print(native_combine(ordered(2), ordered(3)));
    }
}
""", "Integer ABI emission failed")
        probe = build_probe("probe.exe")
        status, text = run_command([probe], root)
        expected = "-2147483648\n2147483647\n1\n0\n9223372036854775807\n42\n2\n3\n5"
        if status or text != expected:
            raise RuntimeError(f"Integer ABI boundary values failed: {text}")

        for index, (arguments, error) in enumerate((
            ('"text", 2147483648, sideEffect()', "c_int argument out of range"),
            ('"text", -2147483649, sideEffect()', "c_int argument out of range"),
            ('"text", 1, -1', "c_size_t argument out of range"),
        )):
            emit(DECLARATIONS + " int64 sideEffect() { print(99); return 0; } "
                 "void main() { NativeBuffer s_buffer = new NativeBuffer(3); unsafe { native_guard("
                 + arguments + "); } }", "Integer argument fault fixture failed")
            probe = build_probe(f"fault-{index}.exe")
            status, text = run_command([probe], root)
            if status != 1 or error not in text or "99" in text or marker.exists():
                raise RuntimeError(f"Integer conversion did not stop before the native call: {text}")

        emit(DECLARATIONS + """\
exception Problem { int64 v_code; }
int64 throwing() { throw Problem(7); }
void main() {
    NativeBuffer s_buffer = new NativeBuffer(3);
    try { unsafe { native_guard("text", throwing(), 0); } }
    catch (Problem v_problem) { print(v_problem.v_code); }
}
""", "Integer argument exception fixture failed")
        probe = build_probe("exception.exe")
        status, text = run_command([probe], root)
        if status or text != "7" or marker.exists():
            raise RuntimeError(f"Integer argument exception did not clean up before the call: {text}")

        emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
             "unsafe { print(native_overflow()); } }", "Integer result fault fixture failed")
        probe = build_probe("overflow.exe")
        status, text = run_command([probe], root)
        if status != 1 or "c_size_t result out of range" not in text or not marker.exists() or marker.read_text(encoding="utf-8") != "x":
            raise RuntimeError(f"Integer result overflow was not checked after exactly one call: {text}")

        for program, header_text, message in (
            ('extern "C" c_int native_int(c_int v_value); void main() { unsafe { print(native_int(1)); } }',
             "#include <stdint.h>\nint64_t native_int(int);\n", "Integer ABI header mismatch was not rejected"),
            ('extern "C" c_size_t native_size(c_size_t v_value); void main() { unsafe { print(native_size(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nint64_t native_size(size_t);\n",
             "Size ABI header mismatch was not rejected"),
        ):
            source.write_text(program, encoding="utf-8")
            header.write_text(header_text, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"{message}: {text}")
        print("PASS checked native integer ABI")


if __name__ == "__main__":
    main()
