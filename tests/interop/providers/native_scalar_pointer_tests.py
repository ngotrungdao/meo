#!/usr/bin/env python3
"""Exercise synchronous typed scalar borrows and native fatal cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import ctypes
import os
import subprocess
import sys
import tempfile

from tests.interop.providers.native_integer_tests import WIDTHS
from tests.interop.providers.native_struct_c_integer_tests import ALIASES
from tests.support.test_support import build_windows_coff_archive


FIXTURES = TESTS
WIDTHS = WIDTHS[:-1]
LOW = ("INT8_MIN", "INT16_MIN", "INT32_MIN", "INT64_MIN", "0", "0", "0", "0")
HIGH = ("INT8_MAX", "INT16_MAX", "INT32_MAX", "INT64_MAX",
        "UINT8_MAX", "UINT16_MAX", "UINT32_MAX", "UINT64_MAX")
DECL = "import std.console { print }; " + "".join(
    f'extern "C" c_int f_{vo}(c_inout {vo} aValue, c_in {vo} bValue, c_inout {vo} cValue);\n'
    for vo, _, _, _ in WIDTHS)
DECL += '''\
extern "C" struct BorrowResult { int32 valueData as "value"; }
extern "C" BorrowResult borrow_result(c_inout c_int valueData);
extern "C" void bool_borrow(c_in bool aValue, c_inout bool bValue);
extern "C" void bool_input(c_in bool aValue);
extern "C" void guard(cstring textValue2, c_in c_int numberValue);
extern "C" void exception_guard(cstring firstValue, c_inout c_int numberValue, cstring lastValue);
extern "C" void late_borrow(c_inout c_int valueData, c_int markerValue);
extern "C" void guard_unsigned(c_in c_unsigned_char numberValue);
extern "C" void incompatible(c_in c_int aValue, c_inout c_long bValue);
extern "C" void incompatible_fixed(c_in int64 aValue, c_in c_long bValue);
extern "C" NativePtr open_alias(c_inout c_int valueData);
extern "C" c_int floats(c_inout float32 aValue, c_in float32 aliasValue, c_inout float64 bValue);
extern "C" void change(c_inout char4 aValue, c_in char4 aliasValue, c_int kindValue);
extern "C" void change_two(c_inout char4 aValue, c_inout char4 bValue, c_int kindValue);
extern "C" c_int change_result(c_inout char4 aValue, c_int kindValue);
extern "C" NativePtr open_mutate(c_inout char4 aValue, c_int kindValue);
extern "C" NativePtr open_resource();
extern "C" void release_resource(NativePtr pointerValue);
extern "C" c_int releases();
'''
DECL += "".join(
    f'extern "C" c_int alias_{vo}(c_in {vo} aValue, c_inout {vo} bValue, c_inout {vo} cValue);\n'
    f'extern "C" {vo} min_{vo}(); extern "C" {vo} max_{vo}();\n'
    f'extern "C" void limits_{vo}(c_inout {vo} aValue);\n'
    for vo, *_ in ALIASES)
SCALARS = [(vo, c) for vo, c, _, _ in WIDTHS] + [
    ("float32", "float"), ("float64", "double"), ("bool", "_Bool"), ("char4", "uint32_t")
] + [(vo, c) for vo, c, *_ in ALIASES]
DECL += "".join(
    f'extern "C" c_int nullable_{vo}(c_in {vo}? aValue, c_inout {vo}? bValue, c_inout {vo}? cValue);\n'
    for vo, _ in SCALARS)
DECL += "".join(
    f'extern "C" c_int widen_first_{vo}(c_in {vo}? aValue, c_inout {vo} bValue);\n'
    f'extern "C" c_int widen_last_{vo}(c_in {vo} aValue, c_inout {vo}? bValue);\n'
    f'extern "C" c_int widen_mut_first_{vo}(c_inout {vo}? aValue, c_in {vo} bValue);\n'
    f'extern "C" c_int widen_mut_last_{vo}(c_inout {vo} aValue, c_in {vo}? bValue);\n'
    for vo, _ in SCALARS)
DECL += '''\
extern "C" c_int nullable_mark(c_inout c_int? aValue);
extern "C" void nullable_late(c_inout c_int? aValue, c_int markerValue);
extern "C" const c_borrow c_int nullable_result(c_inout c_int? aValue);
extern "C" NativePtr nullable_open(c_inout char4? aValue);
extern "C" void nullable_input(c_in bool? aValue);
extern "C" void nullable_mixed(c_in int8? aValue, c_inout int8? bValue, c_in int8? cValue);
extern "C" void nullable_bad(c_inout char4? aValue, c_inout char4? bValue, c_int kindValue);
extern "C" void widen_bad(c_in char4 aValue, c_inout char4? bValue, c_int kindValue);
extern "C" NativePtr widen_open(c_in char4? aValue, c_inout char4 bValue);
extern "C" void widen_late(c_in c_int? aValue, c_inout c_int bValue, c_int markerValue);
extern "C" void widen_guard(cstring textValue2, c_inout c_int? aValue);
extern "C" void widen_exception(cstring firstValue, c_inout c_int? aValue, cstring lastValue);
'''
DECL += "".join(f'extern "C" void nullable_limit_{vo}(c_inout {vo}? aValue);\n'
                for vo, *_ in WIDTHS + ALIASES)
DECL += "".join(f'extern "C" const c_borrow {vo} result_{vo}(c_int modeValue);\n'
                for vo, _ in SCALARS)
DECL += '''\
extern "C" c_borrow int32 mutable_result();
extern "C" void change_result_storage();
extern "C" const c_borrow c_int result_alias(c_inout c_int valueData);
extern "C" const c_borrow bool result_bool_alias(c_inout bool valueData);
extern "C" const c_borrow c_char result_text(cstring textValue2);
extern "C" c_int result_next();
extern "C" const c_borrow int32 ordered_result(c_int aValue, c_int bValue);
extern "C" c_int result_calls();
'''
HEADER = "#include <stdint.h>\n#include <stddef.h>\n#include <limits.h>\n" + "".join(
    f"int f_{vo}({c} *, const {c} *, {c} *);\n" for vo, c, _, _ in WIDTHS)
HEADER += '''\
struct BorrowResult { int32_t value; };
struct BorrowResult borrow_result(int *);
void bool_borrow(const _Bool *, _Bool *);
void bool_input(const _Bool *);
void guard(const char *, const int *);
void exception_guard(const char *, int *, const char *);
void late_borrow(int *, int);
void guard_unsigned(const unsigned char *);
void incompatible(const int *, long *);
void incompatible_fixed(const int64_t *, const long *);
void *open_alias(int *);
int floats(float *, const float *, double *);
void change(uint32_t *, const uint32_t *, int);
void change_two(uint32_t *, uint32_t *, int);
int change_result(uint32_t *, int);
void *open_mutate(uint32_t *, int);
void *open_resource(void);
void release_resource(void *);
int releases(void);
'''
HEADER += "".join(f"int alias_{vo}(const {c} *, {c} *, {c} *);\n"
                  f"{c} min_{vo}(void); {c} max_{vo}(void); void limits_{vo}({c} *);\n"
                  for vo, c, *_ in ALIASES)
HEADER += "".join(f"const {c} *result_{vo}(int);\n" for vo, c in SCALARS)
HEADER += "".join(f"int nullable_{vo}(const {c} *, {c} *, {c} *);\n" for vo, c in SCALARS)
HEADER += "".join(f"int widen_first_{vo}(const {c} *, {c} *);\n"
                  f"int widen_last_{vo}(const {c} *, {c} *);\n"
                  f"int widen_mut_first_{vo}({c} *, const {c} *);\n"
                  f"int widen_mut_last_{vo}({c} *, const {c} *);\n" for vo, c in SCALARS)
HEADER += """\
int nullable_mark(int *);
void nullable_late(int *, int);
const int *nullable_result(int *);
void *nullable_open(uint32_t *);
void nullable_input(const _Bool *);
void nullable_mixed(const int8_t *, int8_t *, const int8_t *);
void nullable_bad(uint32_t *, uint32_t *, int);
void widen_bad(const uint32_t *, uint32_t *, int);
void *widen_open(const uint32_t *, uint32_t *);
void widen_late(const int *, int *, int);
void widen_guard(const char *, int *);
void widen_exception(const char *, int *, const char *);
"""
HEADER += "".join(f"void nullable_limit_{vo}({c} *);\n" for vo, c, *_ in WIDTHS + ALIASES)
HEADER += """\
int32_t *mutable_result(void);
void change_result_storage(void);
const int *result_alias(int *);
const _Bool *result_bool_alias(_Bool *);
const char *result_text(const char *);
int result_next(void);
const int32_t *ordered_result(int, int);
int result_calls(void);
"""
PROVIDER = '#include "api.h"\n#include <stdlib.h>\n#include <stdio.h>\n' + "".join(
    f"int f_{vo}({c} *a, const {c} *b, {c} *d) "
    f"{{ if (a != b || a != d || *a != {lo}) abort(); "
    f"*a = {hi}; if (*b != {hi} || *d != {hi}) abort(); return 1; }}\n"
    for (vo, c, _, _), lo, hi in zip(WIDTHS, LOW, HIGH))
PROVIDER += '''\
struct BorrowResult borrow_result(int *v) { *v = 19; return (struct BorrowResult){42}; }
void bool_borrow(const _Bool *a, _Bool *b) {
    if (a != b || !*a) abort(); *b = 0; if (*a) abort();
}
void bool_input(const _Bool *a) { if (!*a) abort(); *(_Bool *)a = 0; }
void guard(const char *text, const int *number) { (void)text; (void)number; abort(); }
void exception_guard(const char *a, int *b, const char *c) { (void)a; (void)b; (void)c; abort(); }
void late_borrow(int *v, int marker) { if (*v != 1 || marker != 1) abort(); *v = 2; }
void guard_unsigned(const unsigned char *number) { (void)number; abort(); }
void incompatible(const int *a, long *b) { (void)a; (void)b; abort(); }
void incompatible_fixed(const int64_t *a, const long *b) { (void)a; (void)b; abort(); }
static int live, count, registered;
static void check(void) { if (live) { fputs("native resource leak\\n", stderr); _Exit(94); } }
void *open_resource(void) {
    if (!registered) { if (atexit(check)) abort(); registered = 1; }
    void *p = malloc(1); if (!p) abort(); ++live; return p;
}
void release_resource(void *p) { if (p) { --live; ++count; free(p); } }
void *open_alias(int *value) { *value = 33; return open_resource(); }
int releases(void) { return count; }
int floats(float *a, const float *alias, double *b) {
    if (a != alias || *a != 0.1f || *b != 0.125) abort();
    *a = 1.0f / 10.0f + 0.25f; *b = -123.5; return *alias == *a;
}
void change(uint32_t *a, const uint32_t *alias, int kind) {
    if (a != alias) abort();
    *a = kind == 1 ? 0xd800 : kind == 2 ? 0x110000 :
         kind == 3 ? UINT32_MAX : 0x10ffff;
}
void change_two(uint32_t *a, uint32_t *b, int kind) { *a = 'A'; change(b, b, kind); }
int change_result(uint32_t *a, int kind) { change(a, a, kind); return 42; }
void *open_mutate(uint32_t *a, int kind) { change(a, a, kind); return open_resource(); }
'''
PROVIDER += "".join(
    f"int alias_{vo}(const {c} *a, {c} *b, {c} *d) "
    "{ if (a != b || b != d || *a != 0) abort(); "
    "*b = 1; if (*a != 1 || *d != 1) abort(); return 1; }\n"
    f"{c} min_{vo}(void) {{ return {low}; }} {c} max_{vo}(void) {{ return {high}; }}\n"
    f"void limits_{vo}({c} *v) {{ if (*v != {low}) abort(); *v = {high}; }}\n"
    for vo, c, low, high, _ in ALIASES)
PROVIDER += "".join(
    f"int nullable_{vo}(const {c} *a, {c} *b, {c} *d) "
    "{ if (!a || !b || !d) { if (a || b || d) abort(); return 0; } "
    "if (a != b || b != d || *a != 0) abort(); *b = 1; "
    "if (*a != 1 || *d != 1) abort(); return 1; }\n"
    for vo, c in SCALARS)
PROVIDER += "".join(
    f"int widen_{order}_{vo}(const {c} *a, {c} *b) "
    "{ if (!a || a != b || *a != 0) abort(); *b = 1; return *a == 1; }\n"
    for vo, c in SCALARS for order in ("first", "last"))
PROVIDER += "".join(
    f"int widen_mut_{order}_{vo}({c} *a, const {c} *b) "
    "{ if (!a || a != b || *b != 0) abort(); *a = 1; return *b == 1; }\n"
    for vo, c in SCALARS for order in ("first", "last"))
PROVIDER += """\
int nullable_mark(int *a) { if (!a) abort(); *a = 1; return 1; }
void nullable_late(int *a, int marker) { if (!a || *a != 1 || marker != 1) abort(); *a = 2; }
const int *nullable_result(int *a) { if (a) *a = 37; return a; }
void *nullable_open(uint32_t *a) { if (!a) abort(); *a = 0xd800; return open_resource(); }
void nullable_input(const _Bool *a) { if (!a || !*a) abort(); *(_Bool *)a = 0; }
void nullable_mixed(const int8_t *a, int8_t *b, const int8_t *c) {
    if (a || !b || b != c || *b != 0) abort(); *b = 5; if (*c != 5) abort();
}
void nullable_bad(uint32_t *a, uint32_t *b, int kind) { change_two(a, b, kind); }
void widen_bad(const uint32_t *a, uint32_t *b, int kind) {
    if (a != b) abort(); change(b, a, kind);
}
void *widen_open(const uint32_t *a, uint32_t *b) {
    if (a != b) abort(); *b = 0xd800; return open_resource();
}
void widen_late(const int *a, int *b, int marker) {
    if (a != b || *a != 1 || marker != 1) abort(); *b = 2;
}
void widen_guard(const char *text, int *a) { (void)text; (void)a; abort(); }
void widen_exception(const char *a, int *b, const char *c) { (void)a; (void)b; (void)c; abort(); }
"""
PROVIDER += "".join(
    f"void nullable_limit_{vo}({c} *v) {{ if (!v || *v != {lo}) abort(); *v = {hi}; }}\n"
    for (vo, c, *_), lo, hi in zip(WIDTHS, LOW, HIGH))
PROVIDER += "".join(
    f"void nullable_limit_{vo}({c} *v) {{ if (!v || *v != {lo}) abort(); *v = {hi}; }}\n"
    for vo, c, lo, hi, _ in ALIASES)
LIMITS = {vo: (lo, hi) for (vo, _, _, _), lo, hi in zip(WIDTHS, LOW, HIGH)}
LIMITS.update({vo: (lo, hi) for vo, _, lo, hi, _ in ALIASES})
PROVIDER += "".join(
    f"const {c} *result_{vo}(int mode) {{ static {c} value; "
    + (f"if (mode == 4) value = ({c})({LIMITS[vo][0]}); "
       f"else if (mode == 5) value = ({c})({LIMITS[vo][1]}); else " if vo in LIMITS else "")
    + (f"value = ({c})(mode == 8 ? 0x10ffff : mode == 3 ? 0xd800 : mode == 6 ? 0x110000 : "
       f"mode == 7 ? UINT32_MAX : mode == 2 ? 1 : 0); "
       if vo == "char4" else f"value = ({c})(mode == 2 ? 1 : 0); ")
    +
    "return mode == 0 ? 0 : &value; }\n" for vo, c in SCALARS)
PROVIDER += '''\
static int calls, sequence;
static int32_t result_storage = 42;
int32_t *mutable_result(void) { ++calls; return &result_storage; }
void change_result_storage(void) { result_storage = 99; }
const int *result_alias(int *value) { *value = 37; return value; }
const _Bool *result_bool_alias(_Bool *value) { *value = 0; return value; }
const char *result_text(const char *text) { return text; }
int result_next(void) { return ++sequence; }
const int32_t *ordered_result(int a, int b) {
    if (a != 1 || b != 2) abort();
    ++calls; return &result_storage;
}
int result_calls(void) { return calls; }
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    flags = []
    if os.name == "nt":
        cc = compiler.parent / "llvm" / "bin" / "clang.exe"
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={compiler.parent / 'mingw'}",
                 f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                 "-rtlib=libgcc", "-static"]
    with tempfile.TemporaryDirectory(prefix="meo-scalar-borrow-") as directory:
        root = Path(directory)
        tmp = root / "tmp"
        tmp.mkdir()
        env = dict(os.environ, TMP=str(tmp), TEMP=str(tmp), TMPDIR=str(tmp))

        def run(*command, status=0, contains=None, cwd=root):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=env,
                                    capture_output=True, text=True, encoding="utf-8", timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(tmp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(tmp.iterdir())}")
            return result

        api, provider = root / "api.h", root / "provider.c"
        source, generated = root / "program.meo", root / "program.c"
        executable = root / ("probe.exe" if os.name == "nt" else "probe")
        api.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", api, source, generated]
        build = [cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                 "-o", executable, FIXTURES / "memory/allocations/providers/allocation_probe.c", provider]
        if os.name != "nt":
            build.append("-lm")

        def emit(body):
            source.write_text(DECL + "void main() { " + body + " }\n", encoding="utf-8")
            run(*command)
            run(*build)

        body = ""
        for vo, _, low, high in WIDTHS:
            body += (f"{vo} field{vo} = {low}; unsafe {{ print(f_{vo}(field{vo}, field{vo}, field{vo})); }} "
                     f"print(field{vo} == {high}); ")
        for vo, _, _, _, signed in ALIASES:
            typ = "int64" if signed else "uint64"
            body += (f"{typ} field{vo} = 0; unsafe {{ print(alias_{vo}(field{vo}, field{vo}, field{vo})); }} "
                     f"print(field{vo} == 1); "
                     f"unsafe {{ field{vo} = min_{vo}(); limits_{vo}(field{vo}); "
                     f"print(field{vo} == max_{vo}()); }} ")
        body += ("float32 f = 0.1; float64 dValue = 0.125; "
                 "unsafe { print(floats(f, f, dValue)); } "
                 "print(f == (0.1 + 0.25).toFloat32()); print(dValue == -123.5); "
                 "char4 cValue = 'a'; unsafe { change(cValue, cValue, 0); } "
                 "print(cValue.toInt64() == 1114111); "
                 "bool bValue = true; unsafe { bool_input(bValue); } print(bValue); "
                 "unsafe { bool_borrow(bValue, bValue); } print(bValue); "
                 "int64 resultValue = 1; unsafe { BorrowResult rValue = borrow_result(resultValue); "
                 "print(rValue.valueData); } print(resultValue); "
                 "unsafe { own NativeResource ownerData = new NativeResource(open_alias(resultValue), release_resource); } "
                 "print(resultValue); int64 lateValue = 0; unsafe { "
                 "late_borrow(lateValue, alias_c_int(lateValue, lateValue, lateValue)); } print(lateValue);")
        for vo, _ in SCALARS:
            body += (f"unsafe {{ print(result_{vo}(0) == null); "
                     f"print(result_{vo}(1) != null); }} ")
        for vo, _ in SCALARS:
            alias = next((entry for entry in ALIASES if entry[0] == vo), None)
            typ = ("int64" if alias[4] else "uint64") if alias else vo
            zero = "false" if vo == "bool" else "result_char4(1)" if vo == "char4" else "0"
            check = (f"(n_{vo} ?? false)" if vo == "bool" else
                     f"(n_{vo} ?? 'a').toInt64() == 1" if vo == "char4" else
                     f"(n_{vo} ?? 0) == 1")
            body += (f"{typ}? n_{vo} = null; unsafe {{ "
                     f"print(nullable_{vo}(null, null, null)); "
                     f"print(nullable_{vo}(n_{vo}, n_{vo}, n_{vo})); "
                     f"n_{vo} = {zero}; print(nullable_{vo}(n_{vo}, n_{vo}, n_{vo})); }} "
                     f"print(n_{vo} != null); print({check}); ")
        for vo, _ in SCALARS:
            alias = next((entry for entry in ALIASES if entry[0] == vo), None)
            typ = ("int64" if alias[4] else "uint64") if alias else vo
            zero = "false" if vo == "bool" else "(result_char4(1) ?? 'a')" if vo == "char4" else "0"
            check = (f"view{vo}" if vo == "bool" else
                     f"view{vo}.toInt64() == 1" if vo == "char4" else f"view{vo} == 1")
            body += (f"unsafe {{ {typ} view{vo} = {zero}; "
                     f"print(widen_first_{vo}(view{vo}, view{vo})); print({check}); "
                     f"view{vo} = {zero}; print(widen_last_{vo}(view{vo}, view{vo})); "
                     f"print({check}); view{vo} = {zero}; "
                     f"print(widen_mut_first_{vo}(view{vo}, view{vo})); print({check}); "
                     f"view{vo} = {zero}; print(widen_mut_last_{vo}(view{vo}, view{vo})); "
                     f"print({check}); }} ")
        body += ("int64? n_late = 0; bool? n_input = true; int8? n_mix = 0; unsafe { "
                 "nullable_mixed(null, n_mix, n_mix); print(n_mix ?? 0); "
                 "nullable_input(n_input); nullable_late(n_late, nullable_mark(n_late)); "
                 "print(n_late ?? 0); print(nullable_result(n_late) ?? 0); } "
                 "print(n_late ?? 0); print(n_input ?? false); "
                 "int64 itemW_lateValue = 0; unsafe { widen_late(itemW_lateValue, itemW_lateValue, "
                 "nullable_mark(itemW_lateValue)); print(nullable_result(itemW_lateValue) ?? 0); } "
                 "print(itemW_lateValue); bool itemW_constValue = true; unsafe { nullable_input(itemW_constValue); } "
                 "print(itemW_constValue); ")
        for vo, _, _, high in WIDTHS:
            body += (f"unsafe {{ n_{vo} = result_{vo}(4); nullable_limit_{vo}(n_{vo}); "
                     f"print((n_{vo} ?? 0) == {high}); }} ")
        for vo, *_ in ALIASES:
            body += (f"unsafe {{ n_{vo} = result_{vo}(4); nullable_limit_{vo}(n_{vo}); "
                     f"print((n_{vo} ?? 0) == max_{vo}()); }} ")
        for vo, _ in SCALARS:
            if vo not in ("bool", "char4"):
                body += (f"unsafe {{ print((result_{vo}(0) ?? 77) == 77); "
                         f"print((result_{vo}(1) ?? 77) == 0); "
                         f"print((result_{vo}(2) ?? 77) == 1); }} ")
        for vo, _, lo, hi in WIDTHS:
            body += (f"unsafe {{ print((result_{vo}(4) ?? 0) == {lo}); "
                     f"print((result_{vo}(5) ?? 0) == {hi}); }} ")
        for vo, *_ in ALIASES:
            body += (f"unsafe {{ print((result_{vo}(4) ?? 0) == min_{vo}()); "
                     f"print((result_{vo}(5) ?? 0) == max_{vo}()); }} ")
        body += ("unsafe { int32? copyValue = mutable_result(); change_result_storage(); mutable_result(); "
                 "print(copyValue ?? 0); print(ordered_result(result_next(), result_next()) ?? 0); "
                 "print(result_calls()); "
                 "int64 aliasValue = 1; print(result_alias(aliasValue) ?? 0); print(aliasValue); "
                 "bool alias_bool = true; print(result_bool_alias(alias_bool) ?? true); print(alias_bool); "
                 'print(result_text("A") ?? 0); '
                 "print(result_bool(1) ?? true); print(result_bool(2) ?? false); "
                 "print(result_char4(2) != null); print((result_char4(8) ?? 'a').toInt64()); }")
        emit(body)
        expected = ["1", "true"] * len(WIDTHS) + ["1", "true", "true"] * len(ALIASES) + [
            "1", "true", "true", "true", "true", "false", "42", "19", "33", "2"] + \
            ["true", "true"] * len(SCALARS) + ["0", "0", "1", "true", "true"] * len(SCALARS) + \
            ["1", "true"] * (4 * len(SCALARS)) + \
            ["5", "2", "37", "37", "true", "37", "37", "true"] + ["true"] * len(WIDTHS + ALIASES) + \
            ["true"] * (3 * (len(SCALARS) - 2)) + \
            ["true"] * (2 * (len(WIDTHS) + len(ALIASES))) + \
            ["42", "99", "3", "37", "37", "false", "false", "65", "false", "true", "true", "1114111"]
        if run(executable).stdout.splitlines() != expected:
            raise RuntimeError("scalar values or aliases were not preserved")

        for operation in ("result_char4(3);", "print(result_char4(3) != null);",
                          "result_char4(6);", "result_char4(7);"):
            emit("own NativeBuffer buffer = new NativeBuffer(3); unsafe { "
                 "own NativeResource ownerData = new NativeResource(open_resource(), release_resource); "
                 + operation + ' print("UNREACHABLE"); }')
            result = run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
            if "UNREACHABLE" in result.stdout:
                raise RuntimeError("invalid borrowed result reached Meo")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("borrowed result allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected allocation failure {failure}: {text}")
        else:
            raise RuntimeError("borrowed result allocation sweep exceeded limit")

        for kind in (1, 2, 3):
            for operation in (f"change(cValue, cValue, {kind});",
                              f"change_two(cValue, otherValue, {kind});",
                              f"change_two(cValue, cValue, {kind});",
                              f"print(change_result(cValue, {kind}));",
                              f"NativeResource otherOwner = new NativeResource(open_mutate(cValue, {kind}), release_resource);"):
                emit("own NativeBuffer buffer = new NativeBuffer(3); char4 cValue = 'a'; char4 otherValue = 'b'; "
                     "unsafe { own NativeResource ownerData = new NativeResource(open_resource(), release_resource); "
                     + operation + ' print("UNREACHABLE"); }')
                result = run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
                if "UNREACHABLE" in result.stdout:
                    raise RuntimeError("invalid scalar reached Meo")
        emit("char4? cValue = 'a'; unsafe { own NativeResource ownerData = "
             "new NativeResource(open_resource(), release_resource); own NativeResource otherOwner = "
             "new NativeResource(nullable_open(cValue), release_resource); }")
        run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        for kind in (1, 2, 3):
            emit("char4 cValue = 'a'; unsafe { own NativeResource ownerData = "
                 "new NativeResource(open_resource(), release_resource); "
                 f"widen_bad(cValue, cValue, {kind}); }}")
            run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        emit("char4 cValue = 'a'; unsafe { own NativeResource ownerData = "
             "new NativeResource(open_resource(), release_resource); own NativeResource otherOwner = "
             "new NativeResource(widen_open(cValue, cValue), release_resource); }")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("widened allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected widened allocation failure {failure}: {text}")
        else:
            raise RuntimeError("widened allocation sweep exceeded limit")
        for kind in (1, 2, 3):
            emit("char4? cValue = 'a'; char4? otherValue = 'b'; unsafe { own NativeResource ownerData = "
                 "new NativeResource(open_resource(), release_resource); "
                 f"nullable_bad(cValue, otherValue, {kind}); }}")
            run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        emit("char4? cValue = 'a'; unsafe { own NativeResource ownerData = "
             "new NativeResource(open_resource(), release_resource); own NativeResource otherOwner = "
             "new NativeResource(nullable_open(cValue), release_resource); }")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("nullable allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected nullable allocation failure {failure}: {text}")
        else:
            raise RuntimeError("nullable allocation sweep exceeded limit")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected allocation failure {failure}: {text}")
        else:
            raise RuntimeError("allocation sweep exceeded limit")

        emit("own NativeBuffer buffer = new NativeBuffer(3); int64 largeValue = 2147483648; "
             "unsafe { own NativeResource ownerData = new NativeResource(open_resource(), release_resource); "
             'guard("staged", largeValue); print("UNREACHABLE"); }')
        run(executable, status=1, contains="MEO c_int argument out of range")
        emit("int64 largeValue = 2147483648; unsafe { own NativeResource ownerData = "
             "new NativeResource(open_resource(), release_resource); "
             'widen_guard("held", largeValue); }')
        run(executable, status=1, contains="MEO c_int argument out of range")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO c_int argument out of range" in text:
                if failure == 1:
                    raise RuntimeError("input conversion allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected allocation failure {failure}: {text}")
        else:
            raise RuntimeError("input conversion allocation sweep exceeded limit")
        for value in ("2147483648", "-2147483649"):
            emit(f'int64 largeValue = {value}; unsafe {{ guard("staged", largeValue); }}')
            run(executable, status=1, contains="MEO c_int argument out of range")
        emit("uint64 largeValue = 256; unsafe { guard_unsigned(largeValue); }")
        run(executable, status=1, contains="MEO c_unsigned_char argument out of range")
        emit("int64? largeValue = 2147483648; unsafe { own NativeResource ownerData = "
             "new NativeResource(open_resource(), release_resource); "
             "nullable_c_int(largeValue, largeValue, largeValue); }")
        run(executable, status=1, contains="MEO c_int argument out of range")
        for function in ("exception_guard", "widen_exception"):
            source.write_text(
                DECL + 'exception Failure { int64 codeValue; } '
                'string fail_argument() { throw Failure(7); } '
                'void main() { int64 xValue = 3; unsafe { '
                'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
                f'try {{ {function}("held", xValue, fail_argument()); }} '
                'catch (Failure errorValue) { print(errorValue.codeValue); print(xValue); } } }', encoding="utf-8")
            run(*command)
            run(*build)
            if run(executable).stdout.splitlines() != ["7", "3"]:
                raise RuntimeError("exception during argument evaluation changed borrow or skipped cleanup")

        source.write_text(DECL + "void main() {}", encoding="utf-8")
        for bad in (HEADER.replace("const int8_t *", "int8_t *"),
                    HEADER.replace("int8_t *, const int8_t *", "const int8_t *, const int8_t *"),
                    HEADER.replace("int8_t *", "uint8_t *", 1),
                    HEADER.replace("float *, const float *", "int32_t *, const float *"),
                    HEADER.replace("const _Bool *", "const uint8_t *"),
                    HEADER.replace("const _Bool *", "_Bool *"),
                    HEADER.replace("const int *, int *, int *", "const unsigned int *, int *, int *"),
                    HEADER.replace("const int *, int *, int *", "int *, int *, int *"),
                    HEADER.replace("const int8_t *result_int8", "int8_t *result_int8"),
                    HEADER.replace("const int8_t *result_int8", "const volatile int8_t *result_int8"),
                    HEADER.replace("const int8_t *result_int8", "const uint8_t *result_int8"),
                    HEADER.replace("int32_t *mutable_result", "const int32_t *mutable_result"),
                    HEADER.replace("const _Bool *result_bool", "const uint8_t *result_bool"),
                    HEADER.replace("const float *result_float32", "const double *result_float32"),
                    HEADER.replace("nullable_int8(const int8_t *", "nullable_int8(int8_t *"),
                    HEADER.replace("nullable_float32(const float *", "nullable_float32(const double *")):
            api.write_text(bad, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("invalid header modified output")
        api.write_text(HEADER, encoding="utf-8")
        const_probe = root / "const_probe.c"
        const_probe.write_text('#include "api.h"\n'
                               'int f_int8(int8_t *a, const int8_t *b, int8_t *c) '
                               '{ *b = 1; return 0; }\n',
                               encoding="utf-8")
        run(cc, *flags, "-std=c99", "-fsyntax-only", const_probe, status=1)
        for program, diagnostic in (
            (DECL + "void main() { int64 xValue = 1; unsafe { incompatible(xValue, xValue); } }",
             "identical native pointee types"),
            (DECL + "void main() { int64 xValue = 1; unsafe { incompatible_fixed(xValue, xValue); } }",
             "identical native pointee types"),
            (DECL + "void main() { int32 xValue = 1; unsafe { alias_c_int(xValue, xValue, xValue); } }",
             "matching non-null local"),
            ('extern "C" void f(c_in uint8?[] xValue); void main() {}', "cannot be nullable"),
            (DECL + "void main() { unsafe { nullable_int8(0, null, null); } }",
             "matching local"),
            ('extern "C" void f(c_in c_int? aValue, c_in c_long? bValue); '
             'void main() { int64? xValue = 0; unsafe { f(xValue, xValue); } }',
             "identical native pointee types"),
            (DECL + "void main() { int8? xValue = 1; if (xValue != null) { unsafe { f_int8(xValue, xValue, xValue); } } }",
             "matching non-null local"),
            (DECL + "void main() { int8? xValue = null; unsafe { f_int8(xValue, xValue, xValue); } }", "matching non-null local"),
            (DECL + "void main() { int8? xValue = 1; unsafe { widen_first_int8(xValue, xValue); } }", "matching non-null local"),
            (DECL + "void main() { int8? xValue = 1; unsafe { widen_last_int8(xValue, xValue); } }", "matching non-null local"),
            ('extern "C" void f(c_in c_int? aValue, c_in c_long bValue); '
             'void main() { int64 xValue = 0; unsafe { f(xValue, xValue); } }',
             "identical native pointee types"),
            (DECL + "void main() { unsafe { f_int8(1, 1, 1); } }", "matching non-null local"),
            (DECL + "class S { int8 xValue; } void main() { own S itemOwner = new S(); unsafe { f_int8(itemOwner.xValue, itemOwner.xValue, itemOwner.xValue); } }", "matching non-null local"),
            (DECL + "void main() { int16 xValue; unsafe { f_int8(xValue, xValue, xValue); } }", "matching non-null local"),
            (DECL + "void main() { int8 xValue; f_int8(xValue, xValue, xValue); }", "requires an unsafe block"),
            (DECL + "void main() { result_int8(0); }", "requires an unsafe block"),
            ('extern "C" c_borrow int8? f(); void main() {}', "cannot be marked nullable"),
            ('extern "C" c_borrow NativePtr f(); void main() {}', "requires a supported scalar"),
            ('extern "C" int8? f(); void main() {}', "expected"),
            ('extern "C" void f(c_borrow int8 xValue); void main() {}', "expected"),
        ):
            source.write_text(program, encoding="utf-8")
            run(*command, status=1, contains=diagnostic)

        package = root / "lib"
        module = package / "src" / "lib"
        module.mkdir(parents=True)
        (package / "api.h").write_text(HEADER, encoding="utf-8")
        (package / "provider.c").write_text(PROVIDER, encoding="utf-8")
        native = package / ("provider.dylib" if sys.platform == "darwin" else "provider.a")
        if os.name == "nt":
            build_windows_coff_archive(compiler, package / "provider.c", native, root)
        elif sys.platform == "darwin":
            run(cc, "-std=c99", "-dynamiclib", "-install_name", native, "-o", native, package / "provider.c")
        else:
            obj = package / "provider.o"
            run(cc, "-std=c99", "-fPIC", "-c", package / "provider.c", "-o", obj)
            run("ar", "rcs", native, obj)
        (package / "meo.toml").write_text(
            "[package]\nname = 'lib'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{native.name}']\n", encoding="utf-8")
        (module / "main.meo").write_text(
            "module lib; " + DECL +
            'export "C" int64 run(int64 kindValue, bool factoryValue) { char4 cValue = \'a\'; '
            'unsafe { own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'if (factoryValue) { own NativeResource otherOwner = new NativeResource(open_mutate(cValue, kindValue), release_resource); } '
            'else { change(cValue, cValue, kindValue); } } return 99; } '
            'export "C" int64 input_failure(int64 numberValue) { unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'guard("staged", numberValue); } return 99; } '
            'export "C" int64 result_failure() { unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'result_char4(3); } return 99; } '
            'export "C" int64 nullable_failure() { char4? cValue = \'a\'; unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'own NativeResource otherOwner = new NativeResource(nullable_open(cValue), release_resource); '
            '} return 99; } '
            'export "C" int64 widen_failure() { char4 cValue = \'a\'; unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'own NativeResource otherOwner = new NativeResource(widen_open(cValue, cValue), release_resource); '
            '} return 99; } '
            'export "C" int64 count() { unsafe { return releases(); } }', encoding="utf-8")
        bundle = Path(run(compiler, "build", cwd=package).stdout.strip())
        library = bundle / ("lib.dll" if os.name == "nt" else
                            "liblib.dylib" if sys.platform == "darwin" else "liblib.so")
        run(sys.executable, Path(__file__).resolve(), "--consumer", library)
        print("PASS native scalar pointers")


def consumer(path):
    lib = ctypes.CDLL(str(path))
    prefix = "meo_p3_lib_"
    create, destroy, call, count = (getattr(lib, prefix + x) for x in
                                    ("context_create", "context_destroy", "run", "count"))
    create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
    destroy.argtypes = [ctypes.c_void_p]
    call.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.c_uint8, ctypes.POINTER(ctypes.c_int64)]
    count.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    input_failure = getattr(lib, prefix + "input_failure")
    input_failure.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.POINTER(ctypes.c_int64)]
    result_failure = getattr(lib, prefix + "result_failure")
    result_failure.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    nullable_failure = getattr(lib, prefix + "nullable_failure")
    nullable_failure.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    widen_failure = getattr(lib, prefix + "widen_failure")
    widen_failure.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    control = ctypes.c_void_p()
    if create(ctypes.byref(control)):
        raise RuntimeError("context creation failed")
    previous = 0
    for kind in (1, 2, 3):
        for factory in (0, 1):
            context, value = ctypes.c_void_p(), ctypes.c_int64(123)
            if create(ctypes.byref(context)) or call(context, kind, factory, ctypes.byref(value)) != 7:
                raise RuntimeError("invalid scalar did not report MEO_FATAL")
            if value.value != 123 or count(control, ctypes.byref(value)):
                raise RuntimeError("library result changed or count failed")
            previous += 1 + factory
            if value.value != previous:
                raise RuntimeError("native resource release count mismatch")
            value.value = 123
            if call(context, kind, factory, ctypes.byref(value)) != 4 or value.value != 123:
                raise RuntimeError("library context was not poisoned")
            if destroy(context) or count(control, ctypes.byref(value)) or value.value != previous:
                raise RuntimeError("library destruction repeated cleanup")
    context, value = ctypes.c_void_p(), ctypes.c_int64(123)
    if create(ctypes.byref(context)) or input_failure(context, 2147483648, ctypes.byref(value)) != 7:
        raise RuntimeError("input conversion failure did not report MEO_FATAL")
    previous += 1
    if value.value != 123 or destroy(context) or count(control, ctypes.byref(value)) or value.value != previous:
        raise RuntimeError("input conversion failure did not clean up")
    context, value = ctypes.c_void_p(), ctypes.c_int64(123)
    if create(ctypes.byref(context)) or result_failure(context, ctypes.byref(value)) != 7:
        raise RuntimeError("borrowed result failure did not report MEO_FATAL")
    if value.value != 123 or result_failure(context, ctypes.byref(value)) != 4 or value.value != 123:
        raise RuntimeError("borrowed result failure did not poison context")
    previous += 1
    if destroy(context) or count(control, ctypes.byref(value)) or value.value != previous:
        raise RuntimeError("borrowed result failure did not clean up")
    context, value = ctypes.c_void_p(), ctypes.c_int64(123)
    if create(ctypes.byref(context)) or nullable_failure(context, ctypes.byref(value)) != 7:
        raise RuntimeError("nullable failure did not report MEO_FATAL")
    if value.value != 123 or nullable_failure(context, ctypes.byref(value)) != 4 or value.value != 123:
        raise RuntimeError("nullable failure did not poison context")
    previous += 2
    if destroy(context) or count(control, ctypes.byref(value)) or value.value != previous:
        raise RuntimeError("nullable failure did not release owners exactly once")
    context, value = ctypes.c_void_p(), ctypes.c_int64(123)
    if create(ctypes.byref(context)) or widen_failure(context, ctypes.byref(value)) != 7:
        raise RuntimeError("widened failure did not report MEO_FATAL")
    if value.value != 123 or widen_failure(context, ctypes.byref(value)) != 4 or value.value != 123:
        raise RuntimeError("widened failure did not poison context")
    previous += 2
    if destroy(context) or count(control, ctypes.byref(value)) or value.value != previous:
        raise RuntimeError("widened failure did not release owners exactly once")
    if destroy(control):
        raise RuntimeError("library context destruction failed")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--consumer":
        consumer(Path(sys.argv[2]))
    else:
        main()
