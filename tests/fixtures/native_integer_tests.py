#!/usr/bin/env python3
"""Exercise native integer ABI boundaries and failure cleanup."""

import argparse
import os
from pathlib import Path
import re
import sys
import tempfile

from test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = Path(__file__).resolve().parent
DECLARATIONS = """\
extern "C" c_int native_int(c_int v_value);
extern "C" c_size_t native_size(c_size_t v_value);
extern "C" c_int native_combine(c_int v_left, c_size_t v_right);
extern "C" void native_guard(cstring v_text, c_int v_number, c_size_t v_size);
extern "C" c_size_t native_overflow();
extern "C" char4 native_char4(char4 v_value);
extern "C" char4 native_char4_nul();
extern "C" char4 native_char4_bmp();
extern "C" char4 native_char4_supplementary();
extern "C" char4 native_char4_max();
extern "C" char4 native_char4_surrogate();
extern "C" char4 native_char4_too_large();
"""
HEADER = """\
#include <stdint.h>
#include <stddef.h>
int native_int(int);
size_t native_size(size_t);
int native_combine(int, size_t);
void native_guard(const char *, int, size_t);
size_t native_overflow(void);
uint32_t native_char4(uint32_t);
uint32_t native_char4_nul(void);
uint32_t native_char4_bmp(void);
uint32_t native_char4_supplementary(void);
uint32_t native_char4_max(void);
uint32_t native_char4_surrogate(void);
uint32_t native_char4_too_large(void);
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
uint32_t native_char4(uint32_t value) { return value; }
uint32_t native_char4_nul(void) { return UINT32_C(0); }
uint32_t native_char4_bmp(void) { return UINT32_C(0x20ac); }
uint32_t native_char4_supplementary(void) { return UINT32_C(0x1f600); }
uint32_t native_char4_max(void) { return UINT32_C(0x10ffff); }
uint32_t native_char4_surrogate(void) { mark(); return UINT32_C(0xd800); }
uint32_t native_char4_too_large(void) { mark(); return UINT32_C(0x110000); }
"""

WIDTHS = (
    ("int8", "int8_t", "(-128).toInt8()", "(127).toInt8()"),
    ("int16", "int16_t", "(-32768).toInt16()", "(32767).toInt16()"),
    ("int32", "int32_t", "(-2147483648).toInt32()", "(2147483647).toInt32()"),
    ("int64", "int64_t", "-9223372036854775808", "9223372036854775807"),
    ("uint8", "uint8_t", "(0).toUInt8()", "(255).toUInt8()"),
    ("uint16", "uint16_t", "(0).toUInt16()", "(65535).toUInt16()"),
    ("uint32", "uint32_t", "(0).toUInt32()", "(4294967295).toUInt32()"),
    ("uint64", "uint64_t", "(0).toUInt64()", '"18446744073709551615".parseUInt64()'),
    ("bool", "_Bool", "false", "true"),
)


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
                            FIXTURES / "allocation_probe.c", archive, "-lm"])
            return probe

        scalar_declarations = "".join(
            f'extern "C" {vo} scalar_{vo}({vo} v_value);\n' for vo, _, _, _ in WIDTHS)
        scalar_header = "#include <stdint.h>\n" + "".join(
            f"{c} scalar_{vo}({c});\n" for vo, c, _, _ in WIDTHS)
        scalar_provider = "#include <stdint.h>\n" + "".join(
            f"{c} scalar_{vo}({c} value) {{ return value; }}\n" for vo, c, _, _ in WIDTHS)
        header.write_text(HEADER + scalar_header, encoding="utf-8")
        provider.write_text(PROVIDER + scalar_provider, encoding="utf-8")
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

        checks = "".join(
            f"{vo} v_{vo}_{index} = {value}; print(scalar_{vo}(v_{vo}_{index}) == v_{vo}_{index});\n"
            for vo, _, low, high in WIDTHS for index, value in enumerate((low, high)))
        emit(scalar_declarations + "void main() { NativeBuffer s_buffer = new NativeBuffer(3); unsafe {\n"
             + checks + "} }", "Fixed-width ABI emission failed")
        probe = build_probe("scalar.exe")
        status, text = run_command([probe], root)
        if status or text != "\n".join(["true"] * (2 * len(WIDTHS))):
            raise RuntimeError(f"Fixed-width ABI roundtrip failed: {text}")
        for failure in range(1, 65):
            status, text = run_command([probe, failure], root)
            if status == 0:
                if failure == 1:
                    raise RuntimeError("Fixed-width allocation sweep did not exercise an allocation")
                break
            if status != 1 or not re.search(r"VO4 .*allocation failed", text, re.IGNORECASE):
                raise RuntimeError(f"Fixed-width allocation failure {failure} leaked or failed unexpectedly: {text}")
        else:
            raise RuntimeError("Fixed-width allocation sweep exceeded its limit")

        executable = root / ("program.exe" if os.name == "nt" else "program")
        direct_provider = archive
        if sys.platform == "darwin":
            direct_provider = root / "libscalar.dylib"
            require_cc(["-dynamiclib", "-o", direct_provider, provider])
        status, text = run_command([compiler, "--c-header", header, "--native-lib", direct_provider,
                                    source], root)
        if status:
            raise RuntimeError(f"Fixed-width native provider build failed: {text}")
        status, text = run_command([executable], root)
        if status or text != "\n".join(["true"] * (2 * len(WIDTHS))):
            raise RuntimeError(f"Fixed-width native provider roundtrip failed: {text}")

        emit(DECLARATIONS + """\
void main() {
    unsafe {
        print(native_char4((0).toChar4()) == (0).toChar4());
        print(native_char4('A') == 'A');
        print(native_char4('😀') == '😀');
        print(native_char4((1114111).toChar4()) == (1114111).toChar4());
        print(native_char4_nul() == (0).toChar4());
        print(native_char4_bmp() == '€');
        print(native_char4_supplementary() == '😀');
        print(native_char4_max() == (1114111).toChar4());
    }
}
""", "char4 ABI emission failed")
        status, text = run_command([compiler, "--c-header", header, "--native-lib", direct_provider,
                                    source], root)
        if status:
            raise RuntimeError(f"char4 native provider build failed: {text}")
        status, text = run_command([executable], root)
        if status or text != "\n".join(["true"] * 8):
            raise RuntimeError(f"char4 ABI full-range roundtrip failed: {text}")

        for invalid_name in ("native_char4_surrogate", "native_char4_too_large"):
            if marker.exists():
                marker.unlink()
            emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                 "unsafe { print(" + invalid_name + "()); } }",
                 "invalid char4 result fixture failed")
            probe = build_probe(invalid_name + ".exe")
            status, text = run_command([probe], root)
            if status != 1 or "VO4 invalid Unicode scalar from native function" not in text or \
                    not marker.exists() or marker.read_text(encoding="utf-8") != "x":
                raise RuntimeError(f"Malformed native char4 result did not fail after cleanup: {text}")
        if marker.exists():
            marker.unlink()

        for vo, header_type, declaration, error in (
            ("bool", "uint8_t", "bool", "C header signature validation failed"),
            ("int8", "char", "int8", "C header signature validation failed"),
            ("uint8", "int8_t", "uint8", "C header signature validation failed"),
            ("uint32", "float", "uint32", "C header signature validation failed"),
            ("int64", "uint64_t", "int64", "C header signature validation failed"),
            ("char4", "int32_t", "char4", "C header signature validation failed"),
            ("char4", "uint64_t", "char4", "C header signature validation failed"),
            ("char4", "char", "char4", "C header signature validation failed"),
            ("char4", "wchar_t", "char4", "C header signature validation failed"),
        ):
            for result, argument in ((header_type, declaration), (declaration, header_type)):
                c_types = {v: c for v, c, _, _ in WIDTHS}
                c_types["char4"] = "uint32_t"
                result, argument = c_types.get(result, result), c_types.get(argument, argument)
                header.write_text(f"#include <stdint.h>\n#include <stddef.h>\n{result} scalar_{vo}({argument});\n",
                                  encoding="utf-8")
                source.write_text(f'extern "C" {vo} scalar_{vo}({vo} v_x); void main() {{}}', encoding="utf-8")
                output.write_text("preserved", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
                if status == 0 or error not in text or output.read_text(encoding="utf-8") != "preserved":
                    raise RuntimeError(f"Incompatible {vo} signature was accepted: {text}")
        header.write_text(HEADER + scalar_header, encoding="utf-8")
        for program, error in (
            ('extern "C" bool scalar_bool(bool v_x); void main() { print(scalar_bool(true)); }',
             "requires an unsafe block"),
            ('extern "C" uint64 scalar_uint64(uint64 v_x); void main() { uint64? v_x = null; unsafe { print(scalar_uint64(v_x)); } }',
             "expected non-null uint64"),
            ('extern "C" bool scalar_bool(bool v_x); void main() { bool? v_x = null; unsafe { print(scalar_bool(v_x)); } }',
             "expected non-null bool"),
            ('extern "C" char4? scalar_char4(); void main() {}', "external char4 types cannot be nullable"),
            ('extern "C" void scalar_char4(char4? v_x); void main() {}', "external char4 types cannot be nullable"),
        ):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"Invalid scalar declaration or call was accepted: {text}")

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
