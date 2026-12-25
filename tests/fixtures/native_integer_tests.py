#!/usr/bin/env python3
"""Exercise native integer ABI boundaries and failure cleanup."""

import argparse
import ctypes
import os
from pathlib import Path
import re
import sys
import tempfile

from test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = Path(__file__).resolve().parent
DECLARATIONS = "import std.console { print }; " + """\
extern "C" c_int native_int(c_int v_value);
extern "C" c_int native_int_overflow();
extern "C" NativePtr native_resource_open();
extern "C" void native_resource_close(NativePtr v_handle);
extern "C" c_size_t native_size(c_size_t v_value);
extern "C" c_int native_combine(c_int v_left, c_size_t v_right);
extern "C" void native_guard(cstring v_text, c_int v_number, c_size_t v_size);
extern "C" c_size_t native_overflow();
extern "C" c_long native_long(c_long v_value);
extern "C" c_long native_long_min();
extern "C" c_long native_long_max();
extern "C" c_unsigned_long native_ulong(c_unsigned_long v_value);
extern "C" c_unsigned_long native_ulong_max();
extern "C" c_ptrdiff_t native_ptrdiff(c_ptrdiff_t v_value);
extern "C" c_ptrdiff_t native_ptrdiff_min();
extern "C" c_ptrdiff_t native_ptrdiff_max();
extern "C" c_intptr_t native_intptr(c_intptr_t v_value);
extern "C" c_intptr_t native_intptr_min();
extern "C" c_intptr_t native_intptr_max();
extern "C" c_uintptr_t native_uintptr(c_uintptr_t v_value);
extern "C" c_uintptr_t native_uintptr_max();
extern "C" void native_long_guard(c_long v_value);
extern "C" void native_ulong_guard(c_unsigned_long v_value);
extern "C" c_char native_char(c_char v_value);
extern "C" c_char native_char_min();
extern "C" c_char native_char_max();
extern "C" c_signed_char native_signed_char(c_signed_char v_value);
extern "C" c_signed_char native_signed_char_min();
extern "C" c_signed_char native_signed_char_max();
extern "C" c_unsigned_char native_unsigned_char(c_unsigned_char v_value);
extern "C" c_unsigned_char native_unsigned_char_max();
extern "C" c_short native_short(c_short v_value);
extern "C" c_short native_short_min();
extern "C" c_short native_short_max();
extern "C" c_unsigned_short native_unsigned_short(c_unsigned_short v_value);
extern "C" c_unsigned_short native_unsigned_short_max();
extern "C" c_unsigned_int native_unsigned_int(c_unsigned_int v_value);
extern "C" c_unsigned_int native_unsigned_int_max();
extern "C" c_long_long native_long_long(c_long_long v_value);
extern "C" c_long_long native_long_long_min();
extern "C" c_long_long native_long_long_max();
extern "C" c_unsigned_long_long native_unsigned_long_long(c_unsigned_long_long v_value);
extern "C" c_unsigned_long_long native_unsigned_long_long_max();
extern "C" c_intmax_t native_intmax(c_intmax_t v_value);
extern "C" c_intmax_t native_intmax_min();
extern "C" c_intmax_t native_intmax_max();
extern "C" c_intmax_t native_intmax_overflow();
extern "C" c_uintmax_t native_uintmax(c_uintmax_t v_value);
extern "C" c_uintmax_t native_uintmax_max();
extern "C" c_uintmax_t native_uintmax_overflow();
extern "C" void native_char_guard(c_char v_value);
extern "C" void native_signed_char_guard(c_signed_char v_value);
extern "C" void native_short_guard(c_short v_value);
extern "C" void native_unsigned_short_guard(c_unsigned_short v_value);
extern "C" void native_unsigned_int_guard(c_unsigned_int v_value);
extern "C" void native_unsigned_char_guard(c_unsigned_char v_value);
extern "C" void native_intmax_guard(c_intmax_t v_value);
extern "C" void native_uintmax_guard(c_uintmax_t v_value);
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
#include <limits.h>
int native_int(int);
int native_int_overflow(void);
void *native_resource_open(void);
void native_resource_close(void *);
size_t native_size(size_t);
int native_combine(int, size_t);
void native_guard(const char *, int, size_t);
size_t native_overflow(void);
long native_long(long value);
long native_long_min(void);
long native_long_max(void);
unsigned long native_ulong(unsigned long value);
unsigned long native_ulong_max(void);
ptrdiff_t native_ptrdiff(ptrdiff_t value);
ptrdiff_t native_ptrdiff_min(void);
ptrdiff_t native_ptrdiff_max(void);
intptr_t native_intptr(intptr_t value);
intptr_t native_intptr_min(void);
intptr_t native_intptr_max(void);
uintptr_t native_uintptr(uintptr_t value);
uintptr_t native_uintptr_max(void);
void native_long_guard(long value);
void native_ulong_guard(unsigned long value);
char native_char(char value);
char native_char_min(void);
char native_char_max(void);
signed char native_signed_char(signed char value);
signed char native_signed_char_min(void);
signed char native_signed_char_max(void);
unsigned char native_unsigned_char(unsigned char value);
unsigned char native_unsigned_char_max(void);
short native_short(short value);
short native_short_min(void);
short native_short_max(void);
unsigned short native_unsigned_short(unsigned short value);
unsigned short native_unsigned_short_max(void);
unsigned int native_unsigned_int(unsigned int value);
unsigned int native_unsigned_int_max(void);
long long native_long_long(long long value);
long long native_long_long_min(void);
long long native_long_long_max(void);
unsigned long long native_unsigned_long_long(unsigned long long value);
unsigned long long native_unsigned_long_long_max(void);
intmax_t native_intmax(intmax_t value);
intmax_t native_intmax_min(void);
intmax_t native_intmax_max(void);
intmax_t native_intmax_overflow(void);
uintmax_t native_uintmax(uintmax_t value);
uintmax_t native_uintmax_max(void);
uintmax_t native_uintmax_overflow(void);
void native_char_guard(char value);
void native_signed_char_guard(signed char value);
void native_short_guard(short value);
void native_unsigned_short_guard(unsigned short value);
void native_unsigned_int_guard(unsigned int value);
void native_unsigned_char_guard(unsigned char value);
void native_intmax_guard(intmax_t value);
void native_uintmax_guard(uintmax_t value);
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
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
static void mark(void) {
    FILE *file = fopen("calls", "ab");
    if (!file) abort();
    fputc('x', file);
    fclose(file);
}
int native_int(int value) { return value; }
int native_int_overflow(void) { mark(); return INT_MAX; }
void *native_resource_open(void) { static int resource; return &resource; }
void native_resource_close(void *resource) {
    FILE *file = fopen("calls", "ab");
    if (!resource || !file) abort();
    fputc('c', file);
    fclose(file);
}
size_t native_size(size_t value) { return value; }
int native_combine(int left, size_t right) { return left + (int)right; }
void native_guard(const char *text, int number, size_t size) {
    (void)text; (void)number; (void)size;
    mark();
}
size_t native_overflow(void) { mark(); return SIZE_MAX; }
long native_long(long value) { return value; }
long native_long_min(void) { return LONG_MIN; }
long native_long_max(void) { return LONG_MAX; }
unsigned long native_ulong(unsigned long value) { return value; }
unsigned long native_ulong_max(void) { return ULONG_MAX; }
ptrdiff_t native_ptrdiff(ptrdiff_t value) { return value; }
ptrdiff_t native_ptrdiff_min(void) { return PTRDIFF_MIN; }
ptrdiff_t native_ptrdiff_max(void) { return PTRDIFF_MAX; }
intptr_t native_intptr(intptr_t value) { return value; }
intptr_t native_intptr_min(void) { return INTPTR_MIN; }
intptr_t native_intptr_max(void) { return INTPTR_MAX; }
uintptr_t native_uintptr(uintptr_t value) { return value; }
uintptr_t native_uintptr_max(void) { return UINTPTR_MAX; }
void native_long_guard(long value) { (void)value; mark(); }
void native_ulong_guard(unsigned long value) { (void)value; mark(); }
char native_char(char value) { return value; }
char native_char_min(void) { return CHAR_MIN; }
char native_char_max(void) { return CHAR_MAX; }
signed char native_signed_char(signed char value) { return value; }
signed char native_signed_char_min(void) { return SCHAR_MIN; }
signed char native_signed_char_max(void) { return SCHAR_MAX; }
unsigned char native_unsigned_char(unsigned char value) { return value; }
unsigned char native_unsigned_char_max(void) { return UCHAR_MAX; }
short native_short(short value) { return value; }
short native_short_min(void) { return SHRT_MIN; }
short native_short_max(void) { return SHRT_MAX; }
unsigned short native_unsigned_short(unsigned short value) { return value; }
unsigned short native_unsigned_short_max(void) { return USHRT_MAX; }
unsigned int native_unsigned_int(unsigned int value) { return value; }
unsigned int native_unsigned_int_max(void) { return UINT_MAX; }
long long native_long_long(long long value) { return value; }
long long native_long_long_min(void) { return LLONG_MIN; }
long long native_long_long_max(void) { return LLONG_MAX; }
unsigned long long native_unsigned_long_long(unsigned long long value) { return value; }
unsigned long long native_unsigned_long_long_max(void) { return ULLONG_MAX; }
intmax_t native_intmax(intmax_t value) { return value; }
intmax_t native_intmax_min(void) { return INTMAX_MIN; }
intmax_t native_intmax_max(void) { return INTMAX_MAX; }
intmax_t native_intmax_overflow(void) { mark(); return INTMAX_MAX; }
uintmax_t native_uintmax(uintmax_t value) { return value; }
uintmax_t native_uintmax_max(void) { return UINTMAX_MAX; }
uintmax_t native_uintmax_overflow(void) { mark(); return UINTMAX_MAX; }
void native_char_guard(char value) { (void)value; mark(); }
void native_signed_char_guard(signed char value) { (void)value; mark(); }
void native_short_guard(short value) { (void)value; mark(); }
void native_unsigned_short_guard(unsigned short value) { (void)value; mark(); }
void native_unsigned_int_guard(unsigned int value) { (void)value; mark(); }
void native_unsigned_char_guard(unsigned char value) { (void)value; mark(); }
void native_intmax_guard(intmax_t value) { (void)value; mark(); }
void native_uintmax_guard(uintmax_t value) { (void)value; mark(); }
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


def check_c_enum_interop(compiler, cc, ar):
    # C enum tags are not inferred by Meo. An explicitly chosen native
    # integer alias works only when the C implementation makes it compatible;
    # convert Meo enums explicitly at the call boundary.
    with tempfile.TemporaryDirectory(prefix="native-enum-tests-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, wrapper = root / "api.o", root / "combined.c"
        native_library = root / ("api.dylib" if sys.platform == "darwin" else "api.a")
        cc_flags = []
        if os.name == "nt":
            cc_flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                        f"--sysroot={compiler.parent / 'mingw'}"]

        def run(command, description):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{description}: {text}")
            return text

        for unsigned in (False, True):
            if unsigned:
                enum = ("#include <limits.h>\n"
                        "#if UINT_MAX != 4294967295U\n#error unsupported test width\n#endif\n"
                        "enum NativeMode { N_LOW = 0, N_HIGH = UINT_MAX };\n")
                alias, ctype, wrong = "c_unsigned_int", "unsigned int", "c_int"
                low, high, standard = "0", "4294967295", "c2x"
            else:
                enum = "enum NativeMode { N_LOW = -3, N_HIGH = 7 };\n"
                alias, ctype, wrong = "c_int", "int", "c_unsigned_int"
                low, high, standard = "-3", "7", "c11"
            signature = "enum NativeMode native_mode(enum NativeMode);\n"
            header.write_text(enum + signature, encoding="utf-8")
            # UINT_MAX enumerators are not strictly C99/C11: require C23
            # support rather than silently relying on a compiler extension.
            wrapper.write_text('#include "api.h"\n', encoding="utf-8")
            status, text = run_command([cc, *cc_flags, f"-std={standard}", "-pedantic-errors",
                                        "-fsyntax-only", wrapper], root)
            if status:
                if unsigned:
                    print(f"SKIP unsigned C enum (C23 or 32-bit unsigned int unavailable): {text}")
                    continue
                raise RuntimeError(f"C enum header is invalid: {text}")
            wrapper.write_text(
                '#include "api.h"\n'
                f'typedef char value_type[_Generic((enum NativeMode)0, {ctype}: 1, default: -1)];\n'
                f'typedef char function_type[_Generic(&native_mode, {ctype} (*)({ctype}): 1, default: -1)];\n',
                encoding="utf-8")
            status, text = run_command([cc, *cc_flags, f"-std={standard}", "-pedantic-errors",
                                        "-fsyntax-only", wrapper], root)
            if status:
                print(f"SKIP C enum not compatible with {ctype}: {text}")
                continue
            provider.write_text('#include "api.h"\n'
                                'enum NativeMode native_mode(enum NativeMode value) {\n'
                                '    return value == N_LOW ? N_HIGH : N_LOW;\n}\n',
                                encoding="utf-8")
            if os.name == "nt":
                build_windows_coff_archive(compiler, provider, native_library, root, include_dirs=[root])
            elif sys.platform == "darwin":
                # Both executables can load the provider without a dyld environment override.
                run([cc, "-std=c99", "-dynamiclib", "-install_name", native_library,
                     "-o", native_library, provider], "C enum provider dylib")
            else:
                run([cc, "-std=c99", "-c", "-o", obj, provider], "C enum provider compilation")
                run([ar, "rcs", native_library, obj], "C enum provider archive")

            program = (f'import std.console {{ print }}; extern "C" {alias} native_mode({alias} v_value);\n'
                       f'enum Mode : int64 {{ Low = {low}, High = {high} }}\n'
                       'void main() { unsafe {\n'
                       '    print(Mode.fromInt64(native_mode(Mode.Low.toInt64()).toInt64()) == Mode.High);\n'
                       '    print(Mode.fromInt64(native_mode(Mode.High.toInt64()).toInt64()) == Mode.Low);\n'
                       '} }\n')
            source.write_text(program, encoding="utf-8")
            run([compiler, "--emit-c", "--c-header", header, source, output],
                "C enum header validation")
            generated = output.read_text(encoding="utf-8")
            if not re.search(rf"\b{ctype}\s+native_mode\({ctype}\s+\w+\);", generated):
                raise RuntimeError("Generated C did not declare the expected integer prototype")
            wrapper.write_text('#include "api.h"\n#include "program.c"\n', encoding="utf-8")
            exe = root / ("combined.exe" if os.name == "nt" else "combined")
            if os.name == "nt":
                build_windows_executable(compiler, exe, [wrapper, native_library], root, include_dirs=[root],
                                         extra_flags=["-Werror=incompatible-pointer-types"])
            else:
                run([cc, "-std=c99", "-Werror", "-I", root, "-o", exe, wrapper, native_library, "-lm"],
                    "C enum generated prototype and provider link")
            if run([exe], "C enum generated C roundtrip") != "true\ntrue":
                raise RuntimeError("C enum generated C roundtrip returned incorrect values")
            run([compiler, "--c-header", header, "--native-lib", native_library, source],
                "C enum native library link")
            exe = root / ("program.exe" if os.name == "nt" else "program")
            if run([exe], "C enum native library roundtrip") != "true\ntrue":
                raise RuntimeError("C enum native library roundtrip returned incorrect values")

            for result, argument in ((wrong, alias), (alias, wrong)):
                source.write_text(f'extern "C" {result} native_mode({argument} v_value); void main() {{}}',
                                  encoding="utf-8")
                output.write_text("preserved", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
                if status == 0 or "C header signature validation failed" not in text or \
                        output.read_text(encoding="utf-8") != "preserved":
                    raise RuntimeError(f"C enum signedness mismatch was accepted: {text}")
            print(f"PASS C enum compatible with {ctype}, validated and linked")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None
    check_c_enum_interop(compiler, cc, ar)

    with tempfile.TemporaryDirectory(prefix="native-integer-tests-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, marker = root / "api.o", root / "api.a", root / "calls"

        def require_cc(arguments):
            status, text = run_command([cc, *arguments], root)
            if status:
                raise RuntimeError(f"C compiler integer fixture failed: {text}")

        def require_valid_header():
            arguments = ["-x", "c", "-fsyntax-only", header]
            if os.name == "nt":
                arguments = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                             f"--sysroot={compiler.parent / 'mingw'}", *arguments]
            require_cc(arguments)

        def emit(program, message):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status:
                raise RuntimeError(f"{message}: {text}")

        def build_probe(name):
            probe = root / name
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                         include_dirs=[root], extra_flags=["-DMEO_RUNTIME_VALIDATE"])
            else:
                require_cc(["-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", probe,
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
void main() {
    NativeBuffer s_buffer = new NativeBuffer(3);
    unsafe {
        print(native_char(native_char_min()) == native_char_min());
        print(native_char(native_char_max()) == native_char_max());
        print(native_signed_char(native_signed_char_min()) == native_signed_char_min());
        print(native_signed_char(native_signed_char_max()) == native_signed_char_max());
        print(native_short(native_short_min()) == native_short_min());
        print(native_short(native_short_max()) == native_short_max());
        print(native_long_long(native_long_long_min()) == native_long_long_min());
        print(native_long_long(native_long_long_max()) == native_long_long_max());
        print(native_unsigned_char(native_unsigned_char_max()) == native_unsigned_char_max());
        print(native_unsigned_short(native_unsigned_short_max()) == native_unsigned_short_max());
        print(native_unsigned_int(native_unsigned_int_max()) == native_unsigned_int_max());
        print(native_unsigned_long_long(native_unsigned_long_long_max()) == native_unsigned_long_long_max());
        print(native_unsigned_char(7) == 7);
        print(native_unsigned_short(7) == 7);
        print(native_unsigned_int(7) == 7);
        print(native_unsigned_long_long(7) == 7);
        print(native_unsigned_long_long(18446744073709551615) == 18446744073709551615);
    }
}
""", "C fundamental integer ABI emission failed")
        probe = build_probe("fundamental-integers.exe")
        status, text = run_command([probe], root)
        if status or text != "\n".join(["true"] * 17):
            raise RuntimeError(f"C fundamental integer ABI boundaries failed: {text}")
        for index, (call, error) in enumerate((
            ("native_char_guard(native_char_max() + 1)", "c_char argument out of range"),
            ("native_signed_char_guard(native_signed_char_max() + 1)", "c_signed_char argument out of range"),
            ("native_short_guard(native_short_max() + 1)", "c_short argument out of range"),
            ("native_unsigned_char_guard(-1)", "c_unsigned_char argument out of range"),
            ("native_unsigned_char_guard(native_unsigned_char_max() + 1)", "c_unsigned_char argument out of range"),
            ("native_unsigned_short_guard(-1)", "c_unsigned_short argument out of range"),
            ("native_unsigned_short_guard(native_unsigned_short_max() + 1)", "c_unsigned_short argument out of range"),
            ("native_unsigned_int_guard(-1)", "c_unsigned_int argument out of range"),
            ("native_unsigned_int_guard(native_unsigned_int_max() + 1)", "c_unsigned_int argument out of range"),
            ("native_unsigned_long_long(-1)", "c_unsigned_long_long argument out of range"),
        )):
            if marker.exists():
                marker.unlink()
            emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                 "unsafe { " + call + "; } }", "Fundamental integer range fixture failed")
            probe = build_probe(f"fundamental-integer-range-{index}.exe")
            status, text = run_command([probe], root)
            if status != 1 or error not in text or marker.exists():
                raise RuntimeError(f"C fundamental integer range check failed before native call: {text}")
        emit(DECLARATIONS + """\
T identity<T : value>(T v_value) { return v_value; }
int64 ordered(int64 v_value) { print(v_value); return v_value; }
void main() {
    unsafe {
        print(native_int(-2147483648));
        print(native_int(2147483647));
        print(native_int(-1) + 2);
        print(native_size(0));
        print(native_size(123));
        print(identity(native_size(41)) + 1);
        print(native_combine(ordered(2), ordered(3)));
    }
}
""", "Integer ABI emission failed")
        probe = build_probe("probe.exe")
        status, text = run_command([probe], root)
        expected = "-2147483648\n2147483647\n1\n0\n123\n42\n2\n3\n5"
        if status or text != expected:
            raise RuntimeError(f"Integer ABI boundary values failed: {text}")

        # These native integration lanes compile for the host ABI.
        size_max = (1 << (ctypes.sizeof(ctypes.c_size_t) * 8)) - 1
        long_min = -(1 << (ctypes.sizeof(ctypes.c_long) * 8 - 1))
        long_max = (1 << (ctypes.sizeof(ctypes.c_long) * 8 - 1)) - 1
        ulong_max = (1 << (ctypes.sizeof(ctypes.c_ulong) * 8)) - 1
        ptrdiff_min = -(1 << (ctypes.sizeof(ctypes.c_ssize_t) * 8 - 1))
        ptrdiff_max = (1 << (ctypes.sizeof(ctypes.c_ssize_t) * 8 - 1)) - 1
        intptr_min, intptr_max = ptrdiff_min, ptrdiff_max
        uintptr_max = size_max
        limits_source = root / "integer-limits.c"
        limits_source.write_text(
            "#include <inttypes.h>\n#include <stdint.h>\n#include <stdio.h>\n"
            "int main(void) { printf(\"%d\\n%\" PRIdMAX \"\\n%\" PRIdMAX \"\\n%\" PRIuMAX \"\\n\",\n"
            "INTMAX_MIN < INT64_MIN || INTMAX_MAX > INT64_MAX, INTMAX_MIN, INTMAX_MAX, UINTMAX_MAX); }\n",
            encoding="utf-8")
        limits_exe = root / ("integer-limits.exe" if os.name == "nt" else "integer-limits")
        if os.name == "nt":
            build_windows_executable(compiler, limits_exe, [limits_source], root)
        else:
            require_cc(["-std=c99", "-o", limits_exe, limits_source])
        status, limits_text = run_command([limits_exe], root)
        if status:
            raise RuntimeError(f"Could not query target intmax limits: {limits_text}")
        limit_lines = limits_text.splitlines()
        if len(limit_lines) != 4:
            raise RuntimeError(f"Target intmax limit probe returned malformed output: {limits_text}")
        intmax_wider = limit_lines[0] == "1"
        intmax_min, intmax_max, uintmax_max = map(int, limit_lines[1:])
        above_signed = ('print(native_size(9223372036854775808) == 9223372036854775808);'
                        if size_max > (1 << 63) else '')
        emit(DECLARATIONS + f"""\
T identity<T : value>(T v_value) {{ return v_value; }}
void main() {{
    NativeBuffer s_buffer = new NativeBuffer(3);
    unsafe {{
        uint64 v_max = {size_max};
        uint64 v_result = native_overflow();
        print(v_result == v_max);
        print(native_size(v_result) == v_max);
        print(native_size({size_max}) == v_max);
        print(native_size(identity(v_max)).toString() == "{size_max}");
        print(native_size(native_overflow()) == v_max);
        {above_signed}
    }}
}}
""", "Size ABI full-range emission failed")
        probe = build_probe("size-range.exe")
        status, text = run_command([probe], root)
        if status or text != "\n".join(["true"] * (5 + bool(above_signed))) or marker.read_text(encoding="utf-8") != "xx":
            raise RuntimeError(f"Size ABI full-range roundtrip failed: {text}")
        marker.unlink()
        for failure in range(1, 65):
            if marker.exists():
                marker.unlink()
            status, text = run_command([probe, failure], root)
            if status == 0:
                if failure == 1:
                    raise RuntimeError("Size ABI allocation sweep did not exercise an allocation")
                break
            if status != 1 or not re.search(r"MEO .*allocation failed", text, re.IGNORECASE):
                raise RuntimeError(f"Size ABI allocation failure {failure} leaked or failed unexpectedly: {text}")
        else:
            raise RuntimeError("Size ABI allocation sweep exceeded its limit")
        if marker.exists():
            marker.unlink()

        # Model a wider size_t without claiming to test a real wider ABI.  Only
        # the generated helper's parameter and compile-time width guard change;
        # the native call, real fatal cleanup, and allocation probe remain.
        feature = root / "wide-feature.c"
        feature.write_text("#if defined(__SIZEOF_INT128__)\nint main(void) { return 0; }\n"
                           "#else\nint main(void) { return 1; }\n#endif\n", encoding="utf-8")
        feature_exe = root / "wide-feature.exe"
        if os.name == "nt":
            build_windows_executable(compiler, feature_exe, [feature], root)
        else:
            require_cc(["-std=c99", "-Wall", "-Wextra", "-Werror", "-o", feature_exe, feature])
        supported, _ = run_command([feature_exe], root)
        helper = re.search(r"static uint64_t meo_native_size_result\(.*?\n}\n",
                           output.read_text(encoding="utf-8"), re.DOTALL)
        if not helper:
            raise RuntimeError("Could not locate generated size result helper")
        signature = "static uint64_t meo_native_size_result(size_t value) {\n#if SIZE_MAX > UINT64_MAX"
        replacement = "static uint64_t meo_native_size_result(unsigned __int128 value) {\n#if 1"
        if helper.group().count(signature) != 1:
            raise RuntimeError("Could not locate size result width guard")
        for wide in (False, True) if supported == 0 else (False,):
            helper_text = helper.group().replace(signature, replacement) if wide else helper.group()
            warning_source = root / "size-warning.c"
            warning_source.write_text(
                "#include <stdint.h>\n#include <stddef.h>\n#include <stdio.h>\n#include <stdlib.h>\n"
                "#define meo_cleanup_and_exit() exit(1)\n" + helper_text +
                "int main(void) { return meo_native_size_result(0) != 0; }\n", encoding="utf-8")
            warning_exe = root / "size-warning.exe"
            if os.name == "nt":
                build_windows_executable(compiler, warning_exe, [warning_source], root,
                                         extra_flags=["-Wall", "-Wextra", "-Werror"])
            else:
                require_cc(["-std=c99", "-Wall", "-Wextra", "-Werror", "-o", warning_exe, warning_source])
        if supported == 0:
            for name, expression, expected in (
                ("zero", "0", "0"),
                ("max", "UINT64_MAX", "18446744073709551615"),
                ("overflow", "((unsigned __int128)UINT64_MAX + 1)", None),
                ("overflow-more", "((unsigned __int128)UINT64_MAX + 42)", None),
            ):
                emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                     "unsafe { print(native_overflow()); } }", "Wide size model emission failed")
                generated = output.read_text(encoding="utf-8")
                call = "meo_native_size_result(native_overflow())"
                if generated.count(signature) != 1 or generated.count(call) != 1:
                    raise RuntimeError("Wide size model could not locate generated helper and call")
                generated = generated.replace(signature, replacement, 1)
                generated = generated.replace(call, f"meo_native_size_result((native_overflow(), {expression}))", 1)
                output.write_text(generated, encoding="utf-8")
                probe = build_probe(f"wide-size-{name}.exe")
                status, text = run_command([probe], root)
                if marker.read_text(encoding="utf-8") != "x":
                    raise RuntimeError(f"Wide size model did not call provider: {text}")
                marker.unlink()
                if expected is None:
                    if status != 1 or text != "MEO c_size_t result out of range":
                        raise RuntimeError(f"Wide size model did not fail with cleanup: {text}")
                elif status or text != expected:
                    raise RuntimeError(f"Wide size model rejected representable result: {text}")
            print("PASS simulated wider-than-64-bit size result and fatal cleanup")
        else:
            print("SKIP simulated wider-than-64-bit size result: no __int128")

        if supported == 0:
            emit(DECLARATIONS + """\
void main() {
    unsafe {
        NativeResource s_resource = new NativeResource(native_resource_open(), native_resource_close);
        print(native_int_overflow());
    }
}
""", "Simulated wide int result fixture failed")
            generated = output.read_text(encoding="utf-8")
            signature = "static int64_t meo_native_int_result(int value)"
            guard = "if (sizeof(int) > sizeof(int64_t) || INT_MIN < INT64_MIN || INT_MAX > INT64_MAX)"
            call = "meo_native_int_result(native_int_overflow())"
            helper = re.search(re.escape(signature) + r" \{\n.*?\n\}", generated, re.DOTALL)
            if not helper or helper.group().count(guard) != 1 or generated.count(call) != 1:
                raise RuntimeError("Could not locate simulated wide int result helper and single wrapped call")
            changed_helper = helper.group().replace(signature, "static int64_t meo_native_int_result(__int128 value)", 1)
            changed_helper = changed_helper.replace(guard, "if (1)", 1)
            generated = generated.replace(helper.group(), changed_helper, 1)
            generated = generated.replace(
                call, "meo_native_int_result((native_int_overflow(), ((__int128)INT64_MAX + 1)))", 1)
            output.write_text(generated, encoding="utf-8")
            probe = build_probe("simulated-wide-int-result.exe")
            status, text = run_command([probe], root)
            events = marker.read_text(encoding="utf-8") if marker.exists() else ""
            if status != 1 or text != "MEO unsupported C integer width for int" or events != "xc":
                raise RuntimeError(f"Simulated wide int result did not fail after call and one release ({events}): {text}")
            marker.unlink()
            print("PASS simulated wider-than-64-bit int result and resource cleanup")
        else:
            print("SKIP simulated wider-than-64-bit int result: no __int128")

        emit(DECLARATIONS + f"""\
void main() {{
    NativeBuffer s_buffer = new NativeBuffer(3);
    int64 v_long_min = {long_min};
    int64 v_long_max = {long_max};
    int64 v_ptrdiff_min = {ptrdiff_min};
    int64 v_ptrdiff_max = {ptrdiff_max};
    int64 v_intptr_min = {intptr_min};
    int64 v_intptr_max = {intptr_max};
    int64 v_nonnegative = 7;
    uint64 v_ulong_max = {ulong_max};
    uint64 v_uintptr_max = {uintptr_max};
    unsafe {{
        print(native_long(v_long_min) == native_long_min());
        print(native_long(v_long_max) == native_long_max());
        print(native_ulong(v_ulong_max) == native_ulong_max());
        print(native_ulong(v_nonnegative) == 7);
        print(native_ptrdiff(v_ptrdiff_min) == native_ptrdiff_min());
        print(native_ptrdiff(v_ptrdiff_max) == native_ptrdiff_max());
        print(native_intptr(v_intptr_min) == native_intptr_min());
        print(native_intptr(v_intptr_max) == native_intptr_max());
        print(native_uintptr(v_uintptr_max) == native_uintptr_max());
        print(native_uintptr(v_nonnegative) == 7);
    }}
}}
""", "Target-dependent C integer ABI emission failed")
        probe = build_probe("target-integers.exe")
        status, text = run_command([probe], root)
        if status or text != "\n".join(["true"] * 10):
            raise RuntimeError(f"Target-dependent C integer boundaries failed: {text}")
        for failure in range(1, 65):
            status, text = run_command([probe, failure], root)
            if status == 0:
                if failure == 1:
                    raise RuntimeError("Target integer allocation sweep did not exercise an allocation")
                break
            if status != 1 or not re.search(r"MEO .*allocation failed", text, re.IGNORECASE):
                raise RuntimeError(f"Target integer allocation failure {failure} leaked: {text}")
        else:
            raise RuntimeError("Target integer allocation sweep exceeded its limit")
        if marker.exists():
            marker.unlink()

        if (not intmax_wider and
                -(1 << 63) <= intmax_min <= intmax_max <= (1 << 63) - 1):
            signed_max_call = f"native_intmax({intmax_max}) == {intmax_max}"
            signed_min_call = f"native_intmax({intmax_min}) == {intmax_min}"
            signed_result_checks = (
                f"print(native_intmax_min() == {intmax_min});\n"
                f"print(native_intmax_max() == {intmax_max});\n")
        else:
            signed_max_call = signed_min_call = "native_intmax(0) == 0"
            signed_result_checks = ""
        signed_boundary_checks = "" if intmax_wider else (
            f"print({signed_min_call});\n"
            f"print({signed_max_call});\n"
            "print(native_intmax(v_signed) == 7);\n" + signed_result_checks)
        uintmax_wider = uintmax_max > (1 << 64) - 1
        if not uintmax_wider:
            unsigned_max_call = f"native_uintmax({uintmax_max}) == {uintmax_max}"
            unsigned_result_checks = f"print(native_uintmax_max() == {uintmax_max});\n"
        else:
            unsigned_max_call = "native_uintmax(0) == 0"
            unsigned_result_checks = ""
        unsigned_boundary_checks = "" if uintmax_wider else (
            f"print({unsigned_max_call});\n"
            "print(native_uintmax(v_signed) == 7);\n" + unsigned_result_checks)
        if intmax_wider or uintmax_wider:
            unsupported_expected = []
            if intmax_wider:
                unsupported_expected.append(("intmax_t", "c_intmax_t"))
            if uintmax_wider:
                unsupported_expected.append(("uintmax_t", "c_uintmax_t"))
            for native_type, alias in unsupported_expected:
                function = "native_intmax_guard" if native_type == "intmax_t" else "native_uintmax_guard"
                emit(DECLARATIONS + f'void main() {{ NativeBuffer s_buffer = new NativeBuffer(3); '
                     f'unsafe {{ {function}(0); }} }}', "Wide max integer argument fixture failed")
                generated = output.read_text(encoding="utf-8")
                helper_name = "meo_native_intmax_arg" if native_type == "intmax_t" else "meo_native_uintmax_arg"
                helper_match = re.search(
                    rf"static .*? {helper_name}\(.*?\n\}}\n", generated, re.DOTALL)
                guard = ("if (INTMAX_MIN < INT64_MIN || INTMAX_MAX > INT64_MAX)" if native_type == "intmax_t"
                         else "if (UINTMAX_MAX > UINT64_MAX)")
                if not helper_match or helper_match.group().count(guard) != 1:
                    raise RuntimeError(f"Could not locate {native_type} argument width guard")
                generated = generated.replace(helper_match.group(), helper_match.group().replace(guard, "if (1)"), 1)
                output.write_text(generated, encoding="utf-8")
                probe = build_probe(f"wide-{native_type}-argument.exe")
                status, text = run_command([probe], root)
                if status != 1 or f"MEO unsupported C integer width for {native_type}" not in text or marker.exists():
                    raise RuntimeError(f"Wider {native_type} argument did not fail before native call: {text}")

                result_function = "native_intmax_overflow" if native_type == "intmax_t" else "native_uintmax_overflow"
                emit(DECLARATIONS + f'void main() {{ NativeBuffer s_buffer = new NativeBuffer(3); '
                     f'unsafe {{ print({result_function}()); }} }}', "Wide max integer result fixture failed")
                generated = output.read_text(encoding="utf-8")
                helper_name = "meo_native_intmax_result" if native_type == "intmax_t" else "meo_native_uintmax_result"
                helper_match = re.search(
                    rf"static .*? {helper_name}\(.*?\n\}}\n", generated, re.DOTALL)
                guard = ("if (INTMAX_MIN < INT64_MIN || INTMAX_MAX > INT64_MAX)" if native_type == "intmax_t"
                         else "if (UINTMAX_MAX > UINT64_MAX)")
                if not helper_match or helper_match.group().count(guard) != 1:
                    raise RuntimeError(f"Could not locate {native_type} result width guard")
                generated = generated.replace(helper_match.group(), helper_match.group().replace(guard, "if (1)"), 1)
                output.write_text(generated, encoding="utf-8")
                probe = build_probe(f"wide-{native_type}-result.exe")
                status, text = run_command([probe], root)
                if (status != 1 or f"MEO unsupported C integer width for {native_type}" not in text or
                        not marker.exists() or marker.read_text(encoding="utf-8") != "x"):
                    raise RuntimeError(f"Wider {native_type} result did not fail after native call: {text}")
                marker.unlink()

        emit(DECLARATIONS + f"""\
void main() {{
    NativeBuffer s_buffer = new NativeBuffer(3);
    int64 v_signed = 7;
    unsafe {{
        {signed_boundary_checks}
        {unsigned_boundary_checks}
    }}
}}
""", "C intmax ABI boundary emission failed")
        probe = build_probe("intmax-boundaries.exe")
        status, text = run_command([probe], root)
        expected_checks = (3 + 2 * bool(signed_result_checks) if not intmax_wider else 0) + (
            2 + bool(unsigned_result_checks) if not uintmax_wider else 0)
        if status or text != "\n".join(["true"] * expected_checks):
            raise RuntimeError(f"C intmax ABI target boundaries failed: {text}")
        if marker.exists():
            marker.unlink()

        if supported == 0:
            for native_type, arg_signature, result_signature, arg_helper, result_helper, arg_guard, result_call, value in (
                ("intmax_t", "static intmax_t meo_native_intmax_arg(int64_t value)",
                 "static int64_t meo_native_intmax_result(intmax_t value)",
                 "static __int128 meo_native_intmax_arg(int64_t value)",
                 "static int64_t meo_native_intmax_result(__int128 value)",
                 "if (INTMAX_MIN < INT64_MIN || INTMAX_MAX > INT64_MAX)",
                 "meo_native_intmax_result(native_intmax_overflow())",
                 "((__int128)INT64_MAX + 1)"),
                ("uintmax_t", "static uintmax_t meo_native_uintmax_arg(uint64_t value)",
                 "static uint64_t meo_native_uintmax_result(uintmax_t value)",
                 "static unsigned __int128 meo_native_uintmax_arg(uint64_t value)",
                 "static uint64_t meo_native_uintmax_result(unsigned __int128 value)",
                 "if (UINTMAX_MAX > UINT64_MAX)",
                 "meo_native_uintmax_result(native_uintmax_overflow())",
                 "((unsigned __int128)UINT64_MAX + 1)"),
            ):
                arg_function = "native_intmax_guard" if native_type == "intmax_t" else "native_uintmax_guard"
                result_function = "native_intmax_overflow" if native_type == "intmax_t" else "native_uintmax_overflow"
                emit(DECLARATIONS + f'void main() {{ NativeBuffer s_buffer = new NativeBuffer(3); '
                     f'unsafe {{ {arg_function}(0); }} }}', f"Simulated wide {native_type} argument fixture failed")
                generated = output.read_text(encoding="utf-8")
                arg_match = re.search(re.escape(arg_signature) + r" \{\n.*?\n\}", generated, re.DOTALL)
                if not arg_match or arg_match.group().count(arg_guard) != 1:
                    raise RuntimeError(f"Could not locate simulated wide {native_type} argument helper")
                changed_arg = arg_match.group().replace(arg_signature, arg_helper, 1).replace(arg_guard, "if (1)", 1)
                generated = generated.replace(arg_match.group(), changed_arg, 1)
                output.write_text(generated, encoding="utf-8")
                probe = build_probe(f"simulated-wide-{native_type}-argument.exe")
                status, text = run_command([probe], root)
                if (status != 1 or f"MEO unsupported C integer width for {native_type}" not in text or
                        marker.exists()):
                    raise RuntimeError(f"Simulated wide {native_type} argument did not stop before native call: {text}")

                emit(DECLARATIONS + f'void main() {{ NativeBuffer s_buffer = new NativeBuffer(3); '
                     f'unsafe {{ print({result_function}()); }} }}',
                     f"Simulated wide {native_type} result fixture failed")
                generated = output.read_text(encoding="utf-8")
                result_match = re.search(re.escape(result_signature) + r" \{\n.*?\n\}", generated, re.DOTALL)
                if (not result_match or result_match.group().count(arg_guard) != 1 or
                        generated.count(result_call) != 1):
                    raise RuntimeError(f"Could not locate simulated wide {native_type} result helper")
                changed_result = result_match.group().replace(result_signature, result_helper, 1)
                changed_result = changed_result.replace(arg_guard, "if (1)", 1)
                generated = generated.replace(result_match.group(), changed_result, 1)
                generated = generated.replace(
                    result_call, f"meo_native_{'intmax' if native_type == 'intmax_t' else 'uintmax'}_result"
                    f"(({result_function}(), {value}))", 1)
                output.write_text(generated, encoding="utf-8")
                probe = build_probe(f"simulated-wide-{native_type}-result.exe")
                status, text = run_command([probe], root)
                if (status != 1 or f"MEO unsupported C integer width for {native_type}" not in text or
                        not marker.exists() or marker.read_text(encoding="utf-8") != "x"):
                    raise RuntimeError(f"Simulated wide {native_type} result did not fail safely: {text}")
                marker.unlink()
            print("PASS simulated wider-than-64-bit intmax and uintmax guards")
        else:
            print("SKIP simulated wider-than-64-bit max integers: no __int128")

        for alias, function, message in (
            ("c_uintmax_t", "native_uintmax_guard", "c_uintmax_t argument out of range"),
        ):
            emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                 f"unsafe {{ {function}(-1); }} }}", f"Negative {alias} fixture failed")
            probe = build_probe(f"{alias}-negative.exe")
            status, text = run_command([probe], root)
            if status != 1 or message not in text or marker.exists():
                raise RuntimeError(f"Negative signed value entered {alias}: {text}")

        for index, (argument, error) in enumerate((
            ("-1", "c_unsigned_long argument out of range"),
            ("-1", "c_uintptr_t argument out of range"),
        )):
            callee = "native_ulong" if index == 0 else "native_uintptr"
            emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                 "unsafe { " + callee + "(" + argument + "); } }",
                 "Unsigned C integer negative fixture failed")
            probe = build_probe(f"unsigned-negative-{index}.exe")
            status, text = run_command([probe], root)
            if status != 1 or error not in text:
                raise RuntimeError(f"Negative signed value entered unsigned C type: {text}")
        if ctypes.sizeof(ctypes.c_ulong) < 8:
            if marker.exists():
                marker.unlink()
            emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                 f"unsafe {{ native_ulong_guard({ulong_max + 1}); }} }}",
                 "C unsigned long overflow fixture failed")
            probe = build_probe("ulong-overflow.exe")
            status, text = run_command([probe], root)
            if status != 1 or "c_unsigned_long argument out of range" not in text or marker.exists():
                raise RuntimeError(f"C unsigned long range check did not stop before native call: {text}")
        if ctypes.sizeof(ctypes.c_long) < 8:
            emit(DECLARATIONS + " void main() { NativeBuffer s_buffer = new NativeBuffer(3); "
                 f"unsafe {{ native_long_guard({long_max + 1}); }} }}",
                 "C long overflow fixture failed")
            probe = build_probe("long-overflow.exe")
            status, text = run_command([probe], root)
            if status != 1 or "c_long argument out of range" not in text or marker.exists():
                raise RuntimeError(f"C long range check did not stop before native call: {text}")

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
            if status != 1 or not re.search(r"MEO .*allocation failed", text, re.IGNORECASE):
                raise RuntimeError(f"Fixed-width allocation failure {failure} leaked or failed unexpectedly: {text}")
        else:
            raise RuntimeError("Fixed-width allocation sweep exceeded its limit")

        executable = root / ("program.exe" if os.name == "nt" else "program")
        direct_provider = archive
        if sys.platform == "darwin":
            direct_provider = root / "libscalar.dylib"
            require_cc(["-dynamiclib", "-o", direct_provider, provider])
        emit(DECLARATIONS + f"""\
void main() {{ unsafe {{
    uint64 v_max = {size_max};
    print(native_size(v_max) == native_overflow());
}} }}
""", "Size ABI source build emission failed")
        status, text = run_command([compiler, "--c-header", header, "--native-lib", direct_provider, source], root)
        if status:
            raise RuntimeError(f"Size ABI source build failed: {text}")
        status, text = run_command([executable], root)
        if status or text != "true" or marker.read_text(encoding="utf-8") != "x":
            raise RuntimeError(f"Size ABI source build roundtrip failed: {text}")
        marker.unlink()
        emit(scalar_declarations + "void main() { NativeBuffer s_buffer = new NativeBuffer(3); unsafe {\n"
             + checks + "} }", "Fixed-width source build emission failed")
        status, text = run_command([compiler, "--c-header", header, "--native-lib", direct_provider,
                                    source], root)
        if status:
            raise RuntimeError(f"Fixed-width native provider build failed: {text}")
        status, text = run_command([executable], root)
        if status or text != "\n".join(["true"] * (2 * len(WIDTHS))):
            raise RuntimeError(f"Fixed-width native provider roundtrip failed: {text}")
        emit(DECLARATIONS + f"""\
void main() {{ unsafe {{
    int64 v_long_min = {long_min};
    int64 v_long_max = {long_max};
    int64 v_ptrdiff_min = {ptrdiff_min};
    int64 v_ptrdiff_max = {ptrdiff_max};
    int64 v_intptr_min = {intptr_min};
    int64 v_intptr_max = {intptr_max};
    uint64 v_ulong_max = {ulong_max};
    uint64 v_uintptr_max = {uintptr_max};
    print(native_long(v_long_min) == native_long_min());
    print(native_long(v_long_max) == native_long_max());
    print(native_ulong(v_ulong_max) == native_ulong_max());
    print(native_ptrdiff(v_ptrdiff_min) == native_ptrdiff_min());
    print(native_ptrdiff(v_ptrdiff_max) == native_ptrdiff_max());
    print(native_intptr(v_intptr_min) == native_intptr_min());
    print(native_intptr(v_intptr_max) == native_intptr_max());
    print(native_uintptr(v_uintptr_max) == native_uintptr_max());
}} }}
""", "Target integer source build emission failed")
        status, text = run_command([compiler, "--c-header", header, "--native-lib", direct_provider,
                                    source], root)
        if status:
            raise RuntimeError(f"Target integer native provider build failed: {text}")
        status, text = run_command([executable], root)
        if status or text != "\n".join(["true"] * 8):
            raise RuntimeError(f"Target integer native provider roundtrip failed: {text}")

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
            if status != 1 or "MEO invalid Unicode scalar from native function" not in text or \
                    not marker.exists() or marker.read_text(encoding="utf-8") != "x":
                raise RuntimeError(f"Malformed native char4 result did not fail after cleanup: {text}")
        if marker.exists():
            marker.unlink()

        abi_aliases = (
            "c_int", "c_size_t", "c_long", "c_unsigned_long", "c_ptrdiff_t", "c_intptr_t",
            "c_uintptr_t", "c_char", "c_signed_char", "c_unsigned_char", "c_short",
            "c_unsigned_short", "c_unsigned_int", "c_long_long", "c_unsigned_long_long",
            "c_intmax_t", "c_uintmax_t",
        )
        for alias in abi_aliases:
            source.write_text(f"struct {alias} {{ int64 v_value; }} void main() {{}}", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "expected an identifier" not in text:
                raise RuntimeError(f"C ABI pseudo-type {alias} was accepted as a struct name: {text}")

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
                require_valid_header()
                source.write_text(f'extern "C" {vo} scalar_{vo}({vo} v_x); void main() {{}}', encoding="utf-8")
                output.write_text("preserved", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
                if status == 0 or error not in text or output.read_text(encoding="utf-8") != "preserved":
                    raise RuntimeError(f"Incompatible {vo} signature was accepted: {text}")
        alias_c_types = {
            "c_char": "char",
            "c_signed_char": "signed char",
            "c_unsigned_char": "unsigned char",
            "c_short": "short",
            "c_unsigned_short": "unsigned short",
            "c_unsigned_int": "unsigned int",
            "c_long_long": "long long",
            "c_unsigned_long_long": "unsigned long long",
            "c_intmax_t": "intmax_t",
            "c_uintmax_t": "uintmax_t",
        }
        for alias, wrong in (
            ("c_char", "signed char"),
            ("c_signed_char", "char"),
            ("c_unsigned_char", "unsigned short"),
            ("c_short", "int"),
            ("c_unsigned_short", "unsigned int"),
            ("c_unsigned_int", "unsigned long"),
            ("c_long_long", "long"),
            ("c_unsigned_long_long", "unsigned long"),
            ("c_intmax_t", "uintmax_t"),
            ("c_uintmax_t", "intmax_t"),
        ):
            for result, argument in ((wrong, alias), (alias, wrong)):
                result = alias_c_types.get(result, result)
                argument = alias_c_types.get(argument, argument)
                header.write_text(f"#include <stdint.h>\n#include <stddef.h>\n"
                                  f"{result} scalar_{alias}({argument});\n", encoding="utf-8")
                require_valid_header()
                source.write_text(f'extern "C" {alias} scalar_{alias}({alias} v_x); void main() {{}}',
                                  encoding="utf-8")
                output.write_text("preserved", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
                if status == 0 or "C header signature validation failed" not in text or \
                        output.read_text(encoding="utf-8") != "preserved":
                    raise RuntimeError(f"Incompatible exact C alias {alias} signature was accepted: {text}")
        header.write_text(HEADER + scalar_header, encoding="utf-8")
        for program, error in (
            ('import std.console { print }; extern "C" bool scalar_bool(bool v_x); void main() { print(scalar_bool(true)); }',
             "requires an unsafe block"),
            ('import std.console { print }; extern "C" uint64 scalar_uint64(uint64 v_x); void main() { uint64? v_x = null; unsafe { print(scalar_uint64(v_x)); } }',
             "expected non-null uint64"),
            ('import std.console { print }; extern "C" c_size_t native_size(c_size_t v_x); void main() { uint64? v_x = null; unsafe { print(native_size(v_x)); } }',
             "expected non-null uint64"),
            ('import std.console { print }; extern "C" bool scalar_bool(bool v_x); void main() { bool? v_x = null; unsafe { print(scalar_bool(v_x)); } }',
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
            ('"text", 1, negative()', "c_size_t argument out of range"),
        )):
            emit(DECLARATIONS + " int64 sideEffect() { print(99); return 0; } int64 negative() { return -1; } "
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

        if size_max < (1 << 64) - 1:
            emit(DECLARATIONS + ' void main() { NativeBuffer s_buffer = new NativeBuffer(3); '
                 'unsafe { native_guard("text", 1, 18446744073709551615); } }',
                 "Size ABI narrowing fixture failed")
            probe = build_probe("size-overflow.exe")
            status, text = run_command([probe], root)
            if status != 1 or "c_size_t argument out of range" not in text or marker.exists():
                raise RuntimeError(f"Size ABI narrowing did not fail before native call: {text}")

        for program, header_text, message in (
            ('import std.console { print }; extern "C" c_int native_int(c_int v_value); void main() { unsafe { print(native_int(1)); } }',
             "#include <stdint.h>\nint64_t native_int(int);\n", "Integer ABI header mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_size_t native_size(c_size_t v_value); void main() { unsafe { print(native_size(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nint64_t native_size(size_t);\n",
             "Size ABI header mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_size_t native_size(c_size_t v_value); void main() { unsafe { print(native_size(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nsize_t native_size(int64_t);\n",
             "Size ABI parameter mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_long native_long(c_long v_value); void main() { unsafe { print(native_long(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nlong long native_long(long);\n",
             "C long result mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_long native_long(c_long v_value); void main() { unsafe { print(native_long(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nlong native_long(long long);\n",
             "C long parameter mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_unsigned_long native_ulong(c_unsigned_long v_value); void main() { unsafe { print(native_ulong(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nunsigned int native_ulong(unsigned long);\n",
             "C unsigned long mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_ptrdiff_t native_ptrdiff(c_ptrdiff_t v_value); void main() { unsafe { print(native_ptrdiff(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nint native_ptrdiff(ptrdiff_t);\n",
             "ptrdiff_t result mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_intptr_t native_intptr(c_intptr_t v_value); void main() { unsafe { print(native_intptr(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nintptr_t native_intptr(int);\n",
             "intptr_t parameter mismatch was not rejected"),
            ('import std.console { print }; extern "C" c_uintptr_t native_uintptr(c_uintptr_t v_value); void main() { unsafe { print(native_uintptr(1)); } }',
             "#include <stdint.h>\n#include <stddef.h>\nuintptr_t native_uintptr(unsigned int);\n",
             "uintptr_t parameter mismatch was not rejected"),
        ):
            source.write_text(program, encoding="utf-8")
            header.write_text(header_text, encoding="utf-8")
            require_valid_header()
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"{message}: {text}")
        print("PASS checked native integer ABI")


if __name__ == "__main__":
    main()
