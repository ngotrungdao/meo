#!/usr/bin/env python3
"""Explicit type-erased, non-owning C pointers preserve the declared ABI.

The provider keeps its static storage alive across calls. Unsafe users must
ensure its actual pointee type, constness, alignment, bounds and lifetime
after erasure; arguments must not be retained or freed by native callees.
Returning call-scoped argument storage through c_ptr is not permitted.
"""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import subprocess
import tempfile

from tests.support.test_support import build_windows_executable
from tests.interop.providers.native_struct_c_integer_tests import ALIASES


SCALARS = [
    ("int8", "int8_t"), ("int16", "int16_t"), ("int32", "int32_t"),
    ("int64", "int64_t"), ("uint8", "uint8_t"), ("uint16", "uint16_t"),
    ("uint32", "uint32_t"), ("uint64", "uint64_t"), ("float32", "float"),
    ("float64", "double"), ("bool", "_Bool"), ("char4", "uint32_t"),
] + [(vo, c) for vo, c, *_ in ALIASES]
DECL = "import std.console { print }; " + '''
extern "C" struct Item { c_int numberValue as "number"; }
extern "C" c_ptr c_int values();
extern "C" const c_ptr c_int readonly();
extern "C" c_ptr Item item();
extern "C" c_ptr c_int absent();
extern "C" c_int check(c_ptr c_int p, const c_ptr c_int qValue);
extern "C" c_int check_item(const c_ptr Item p);
extern "C" c_int check_null(c_ptr c_int p, const c_ptr Item qValue);
extern "C" void advance_storage();
extern "C" c_owned c_int open_owned();
extern "C" void release_owned(c_inout c_int p);
extern "C" c_int released();
extern "C" c_int slots(c_in c_ptr c_int aValue, c_inout c_ptr c_int? bValue);
extern "C" c_int reverse_slots(c_inout c_ptr c_int? aValue, c_in c_ptr c_int bValue);
extern "C" c_int const_slots(c_in const c_ptr c_int aValue, c_inout const c_ptr c_int bValue);
extern "C" c_int read_slot(c_in const c_ptr c_int aValue);
extern "C" void item_slot(c_inout c_ptr Item itemValue);
extern "C" c_int late_slot(c_in c_ptr c_int p, c_int markerValue);
extern "C" c_int set_slot(c_inout c_ptr c_int p);
extern "C" void clear_slot(c_inout c_ptr c_int p);
extern "C" void input_slot(c_in c_ptr c_int p);
extern "C" void slot_guard(cstring textValue2, c_inout c_ptr c_int p, c_int markerValue);
extern "C" void slot_exception(cstring textValue2, c_inout c_ptr c_int p, cstring lastValue);
extern "C" c_int dual_slots(c_inout c_ptr c_int aValue, c_inout c_ptr c_int bValue);
extern "C" c_int dual_const_slots(c_inout const c_ptr c_int aValue, c_inout const c_ptr c_int bValue);
extern "C" c_ptr uint8 bytes();
extern "C" const c_ptr uint8 const_bytes();
extern "C" c_int byte_at(c_int indexValue);
extern "C" void arm_byte_guard();
'''
DECL += "".join(
    f'extern "C" const c_ptr {vo} get_{vo}(); '
    f'extern "C" c_int accept_{vo}(const c_ptr {vo} p); '
    f'extern "C" void slot_{vo}(c_inout const c_ptr {vo} p);\n'
    for vo, _ in SCALARS)
HEADER = '''#include <stdint.h>
#include <stddef.h>
struct Item { int number; };
int *values(void);
const int *readonly(void);
struct Item *item(void);
int *absent(void);
int check(int *, const int *);
int check_item(const struct Item *);
int check_null(int *, const struct Item *);
void advance_storage(void);
int *open_owned(void);
void release_owned(int *);
int released(void);
int slots(int *const *, int **);
int reverse_slots(int **, int *const *);
int const_slots(const int *const *, const int **);
int read_slot(const int *const *);
void item_slot(struct Item **);
int late_slot(int *const *, int);
int set_slot(int **);
void clear_slot(int **);
void input_slot(int *const *);
void slot_guard(const char *, int **, int);
void slot_exception(const char *, int **, const char *);
int dual_slots(int **, int **);
int dual_const_slots(const int **, const int **);
uint8_t *bytes(void);
const uint8_t *const_bytes(void);
int byte_at(int);
void arm_byte_guard(void);
'''
HEADER += "".join(f"const {c} *get_{vo}(void); int accept_{vo}(const {c} *); "
                  f"void slot_{vo}(const {c} **);\n"
                  for vo, c in SCALARS)
PROVIDER = '''
#include "api.h"
#include <stdlib.h>
#include <stdio.h>
static int data[] = {17, 18};
static const int ro = 41;
static const int ro2 = 42;
static struct Item obj = {29};
static int releases, live, registered;
static void check_live(void) { if (live) { fputs("native owner leak\\n", stderr); _Exit(94); } }
int *values(void) { return data; }
const int *readonly(void) { return &ro; }
struct Item *item(void) { return &obj; }
int *absent(void) { return NULL; }
int check(int *p, const int *q) { return p == data && q == &ro && p[1] == 18 && *q == 41; }
int check_item(const struct Item *p) { return p == &obj && p->number == 30; }
int check_null(int *p, const struct Item *q) { return !p && !q; }
void advance_storage(void) { ++obj.number; }
int *open_owned(void) {
    if (!registered) { if (atexit(check_live)) abort(); registered = 1; }
    int *p = malloc(sizeof(*p)); if (!p) abort(); *p = 1; ++live; return p;
}
void release_owned(int *p) { ++releases; --live; free(p); }
int released(void) { return releases; }
int slots(int *const *a, int **b) {
    if (!b) return a && !*a;
    if (a != b || *a != NULL) abort();
    *b = data; return *a == data;
}
int reverse_slots(int **a, int *const *b) {
    if (a != b || *b != NULL) abort(); *a = data; return *b == data;
}
int const_slots(const int *const *a, const int **b) {
    if (a != b || *a) abort();
    *b = &ro; return *a == &ro;
}
int read_slot(const int *const *a) { return a && *a == data; }
void item_slot(struct Item **p) { *p = &obj; }
int late_slot(int *const *p, int marker) { return marker && *p == data; }
int set_slot(int **p) { *p = data; return 1; }
void clear_slot(int **p) { *p = NULL; }
void input_slot(int *const *p) { *(int **)p = NULL; }
void slot_guard(const char *s, int **p, int x) { (void)s; (void)p; (void)x; abort(); }
void slot_exception(const char *s, int **p, const char *x) { (void)s; (void)p; (void)x; abort(); }
int dual_slots(int **a, int **b) {
    if (a != b || *a != data) abort();
    *a = data + 1; if (*b != data + 1) abort();
    *b = data; if (*a != data) abort();
    *a = data + 1; return 1;
}
int dual_const_slots(const int **a, const int **b) {
    if (a != b || *a != &ro) abort();
    *a = &ro2; if (*b != &ro2) abort();
    *b = &ro; if (*a != &ro) abort();
    *b = &ro2; return 1;
}
int dual_result(int *a, const int *b) { return a == data + 1 && b == &ro2; }
static uint8_t byte_data[] = {10, 20, 30, 40, 50};
uint8_t *bytes(void) { return byte_data; }
const uint8_t *const_bytes(void) { return byte_data; }
int byte_at(int i) { return byte_data[i]; }
static void check_bytes_unchanged(void) {
    static const uint8_t expected[] = {10, 20, 30, 40, 50};
    for (size_t i = 0; i < sizeof(expected); ++i)
        if (byte_data[i] != expected[i]) { fputs("partial native copy\\n", stderr); _Exit(95); }
}
void arm_byte_guard(void) { if (atexit(check_bytes_unchanged)) abort(); }
'''
DECL += 'extern "C" c_int dual_result(c_ptr c_int aValue, const c_ptr c_int bValue);\n'
HEADER += 'int dual_result(int *, const int *);\n'
PROVIDER += "".join(
    f"static {c} scalar_{vo}; const {c} *get_{vo}(void) {{ return &scalar_{vo}; }} "
    f"int accept_{vo}(const {c} *p) {{ return p == &scalar_{vo}; }} "
    f"void slot_{vo}(const {c} **p) {{ *p = &scalar_{vo}; }}\n"
    for vo, c in SCALARS)
BODY = '''
void main() {
    unsafe {
        NativePtr valuesValue = values();
        NativeConstPtr readonly = readonly();
        NativePtr itemValue = item();
        NativePtr nullValue = absent();
        print(nullValue == null);
        print(check_null(null, null));
        print(check_null(nullValue, null));
        advance_storage();
        print(check(valuesValue, readonly));
        print(check_item(itemValue));
        {
            own NativeResource ownedOwner = new NativeResource(open_owned(), release_owned);
            print(released());
        }
        print(released());
        NativePtr slotValue;
        NativeConstPtr constValue;
        print(slots(slotValue, null));
        print(slots(slotValue, slotValue));
        print(check(slotValue, readonly));
        print(const_slots(constValue, constValue));
        print(check(slotValue, constValue));
        print(read_slot(slotValue));
        NativePtr structValue;
        item_slot(structValue);
        print(check_item(structValue));
        slotValue = null;
        print(late_slot(slotValue, set_slot(slotValue)));
        input_slot(slotValue);
        print(check(slotValue, readonly));
        clear_slot(slotValue);
        print(slotValue == null);
        print(reverse_slots(slotValue, slotValue));
        print(check(slotValue, readonly));
'''
BODY += "".join(f"        print(accept_{vo}(get_{vo}()));\n" for vo, _ in SCALARS)
BODY += "".join(f"        slot_{vo}(constValue); print(accept_{vo}(constValue));\n" for vo, _ in SCALARS)
BODY += "    }\n}\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-typed-pointers-") as directory:
        root = Path(directory)
        source, header, generated = (root / n for n in ("program.meo", "api.h", "program.c"))
        provider = root / "provider.c"
        exe = root / ("program.exe" if os.name == "nt" else "program")

        def run(*command, success=True, contains=None):
            result = subprocess.run([str(x) for x in command], cwd=root,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if (result.returncode == 0) != success or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            return result.stdout.splitlines()

        source.write_text(DECL + BODY, encoding="utf-8")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        run(*command)
        if os.name == "nt":
            build_windows_executable(compiler, exe, [generated, provider], root, include_dirs=[root],
                                     extra_flags=["-Werror=incompatible-pointer-types"])
        else:
            run(cc, "-std=c99", "-Werror=incompatible-pointer-types", "-I", root, "-o", exe, generated, provider, "-lm")
        if run(exe) != (["true", "1", "1", "1", "1", "0", "1"] + ["1"] * 9 +
                        ["true", "1", "1"] + ["1"] * (2 * len(SCALARS))):
            raise RuntimeError("borrowed pointer identity, null or owner cleanup failed")

        for invalid in (
            HEADER.replace("int *values(void);", "long *values(void);"),
            HEADER.replace("const int *readonly(void);", "int *readonly(void);"),
            HEADER.replace("int check(int *, const int *);", "int check(const int *, const int *);"),
            HEADER.replace("const struct Item *);", "struct Item *);", 1),
            HEADER.replace("int *values(void);", "int **values(void);"),
            HEADER.replace("int *const *, int **", "const int *const *, int **"),
            HEADER.replace("int *const *, int **", "int **, int **"),
            HEADER.replace("const int *const *, const int **", "const int *const *, int **"),
            HEADER.replace("struct Item **", "struct Wrong **"),
        ):
            header.write_text(invalid, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, success=False, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("header mismatch modified generated output")
        header.write_text(HEADER, encoding="utf-8")
        cases = (
            ("void main() { values(); }", "requires an unsafe block"),
            ("void main() { unsafe { check(readonly(), readonly()); } }",
             "expected NativePtr, got NativeConstPtr"),
            ("void main() { unsafe { NativePtr p = open_owned(); } }",
             "owned C pointer result requires a NativeResource constructor"),
            ("void main() { unsafe { own NativeResource rOwner = new NativeResource(values(), release_owned); } }",
             "requires a direct external factory call returning NativePtr or c_owned pointer"),
            ("void main() { unsafe { own NativeResource rOwner = new NativeResource(open_owned(), release_owned); "
             "check(rOwner, readonly()); } }", "strong owner"),
            ('extern "C" c_ptr NativePtr bad(); void main() {}',
             "C pointer result requires a supported scalar or C struct type"),
            ('extern "C" void bad(c_ptr c_int? p); void main() {}',
             "c_ptr pointee cannot be nullable or an array"),
            ("void main() { unsafe { NativePtr p; const_slots(p, p); } }",
             "C pointer-to-pointer argument requires a matching"),
            ("void main() { unsafe { NativeConstPtr p; slots(p, null); } }",
             "C pointer-to-pointer argument requires a matching"),
            ("void main() { unsafe { slots(null, null); } }",
             "C pointer-to-pointer argument requires a matching"),
            ('extern "C" void mixed(c_in c_ptr c_int aValue, c_inout const c_ptr c_int bValue); '
             "void main() { unsafe { NativePtr p; mixed(p, p); } }",
             "C pointer-to-pointer argument requires a matching"),
            ('extern "C" void mixed(c_in c_ptr c_int aValue, c_in const c_ptr c_int bValue); '
             "void main() { unsafe { NativePtr p; mixed(p, p); } }",
             "C pointer-to-pointer aliases require identical"),
            ('extern "C" void mixed(c_in c_ptr c_int aValue, c_inout c_ptr c_long bValue); '
             "void main() { unsafe { NativePtr p; mixed(p, p); } }",
             "C pointer-to-pointer aliases require identical"),
            ('extern "C" void bad_release(c_inout c_ptr c_int p); '
             "void main() { unsafe { own NativeResource rOwner = new NativeResource(open_owned(), bad_release); } }",
             "release function must have a matching pointer signature"),
            ("void main() { unsafe { own NativeResource rOwner = new NativeResource(values(), release_owned); } }",
             "requires a direct external factory call returning NativePtr or c_owned pointer"),
        )
        for body, diagnostic in cases:
            source.write_text(DECL + body, encoding="utf-8")
            run(*command, success=False, contains=diagnostic)

        def compile_body(body):
            source.write_text(DECL + body, encoding="utf-8")
            run(*command)
            if os.name == "nt":
                build_windows_executable(compiler, exe, [generated, provider], root, include_dirs=[root])
            else:
                run(cc, "-std=c99", "-I", root, "-o", exe, generated, provider, "-lm")

        compile_body('void main() { unsafe { NativePtr dual = values(); '
                     'NativeConstPtr dualconst = readonly(); '
                     'print(dual_slots(dual, dual)); '
                     'print(dual_const_slots(dualconst, dualconst)); '
                     'print(dual_result(dual, dualconst)); } }')
        if run(exe) != ["1", "1", "1"]:
            raise RuntimeError("mutable pointer aliases lost native mutations")
        # A duplicate assignment is observationally indistinguishable here;
        # assert one emitted copyback per distinct local in addition to the
        # runtime identity and final-value checks.
        code = generated.read_text(encoding="utf-8")
        for name in ("dual", "dualconst"):
            copies = re.findall(rf"^\s*meo_v_{name.encode().hex()} = meo_native_borrow_\d+;$",
                                code, re.MULTILINE)
            if len(copies) != 1:
                raise RuntimeError(f"expected exactly one copyback for {name}, got {len(copies)}")

        compile_body('exception Failure { int64 codeValue; } '
                     'string fail_argument() { throw Failure(7); } '
                     'void main() { unsafe { NativePtr p; '
                     '{ own NativeResource rOwner = new NativeResource(open_owned(), release_owned); '
                     'try { slot_exception("held", p, fail_argument()); } '
                     'catch (Failure e) { print(e.codeValue); print(p == null); } } '
                     'print(released()); } }')
        if run(exe) != ["7", "true", "1"]:
            raise RuntimeError("exception changed pointer or skipped owner cleanup")
        compile_body('void main() { unsafe { NativePtr p; '
                     'own NativeResource rOwner = new NativeResource(open_owned(), release_owned); '
                     'slot_guard("held", p, 2147483648); } }')
        result = subprocess.run([str(exe)], cwd=root, capture_output=True, text=True, timeout=120)
        if result.returncode != 1 or "MEO c_int argument out of range" not in result.stderr or "native owner leak" in result.stderr:
            raise RuntimeError(f"fatal input cleanup failed: {result.returncode} {result.stderr}")

        # Probe each allocation before the fatal conversion, including the
        # earlier cstring and resource owner, while native output is uncalled.
        probe = TESTS / "memory/allocations/providers/allocation_probe.c"
        if os.name == "nt":
            build_windows_executable(compiler, exe, [probe, provider], root, include_dirs=[root],
                                     extra_flags=["-DMEO_RUNTIME_VALIDATE"])
        else:
            run(cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", exe, probe, provider, "-lm")
        for failure in range(1, 65):
            result = subprocess.run([str(exe), str(failure)], cwd=root, capture_output=True,
                                    text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != 1:
                raise RuntimeError(f"allocation failure cleanup {failure}: {result.returncode} {text}")
            if "MEO c_int argument out of range" in text:
                if failure == 1:
                    raise RuntimeError("allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"allocation failure cleanup {failure}: {text}")
        else:
            raise RuntimeError("allocation sweep exceeded limit")

        # Both intervals are half-open: buffer[offset, offset+count) and
        # native[nativeOffset, nativeOffset+count), within [0, nativeBound).
        # The caller guarantees native storage is accessible, alive and not
        # concurrently mutated. A zero count permits null but still checks ranges.
        copy_body = '''
exception CopyProblem { int64 codeValue; }
int64 copy_fail() { throw CopyProblem(73); }
void main() {
    own NativeBuffer bOwner = new NativeBuffer(5);
    unsafe {
        NativePtr p = bytes();
        NativeConstPtr qValue = const_bytes();
        qValue.copyToBuffer(bOwner, 1, 2, 5, 3);
        print(bOwner[0]); print(bOwner[1]); print(bOwner[3]); print(bOwner[4]);
        bOwner[0] = 77; bOwner[1] = 88;
        p.copyFromBuffer(bOwner, 0, 3, 5, 2);
        print(byte_at(2)); print(byte_at(3)); print(byte_at(4));
        p.copyToBuffer(bOwner, 1, 2, 5, 3);
        print(bOwner[0]); print(bOwner[1]); print(bOwner[2]); print(bOwner[3]); print(bOwner[4]);
        NativePtr nullValue;
        nullValue.copyToBuffer(bOwner, 5, 0, 0, 0);
        nullValue.copyFromBuffer(bOwner, 5, 5, 5, 0);
        try { qValue.copyToBuffer(bOwner, 0, 0, 5, copy_fail()); }
        catch (CopyProblem e) { print(e.codeValue); }
        print(bOwner[0]); print(byte_at(3));
    }
}
'''
        compile_body(copy_body)
        copy_expected = ["0", "30", "50", "0", "30", "77", "88",
                         "77", "30", "77", "88", "0", "73", "77", "77"]
        if run(exe) != copy_expected:
            raise RuntimeError("bounded pointer copy or exception behavior failed")
        for body, diagnostic in (
            ("void main() { NativePtr p; own NativeBuffer bOwner = new NativeBuffer(1); "
             "p.copyToBuffer(bOwner, 0, 0, 1, 1); }", "requires an unsafe block"),
            ("void main() { NativeConstPtr p; own NativeBuffer bOwner = new NativeBuffer(1); "
             "unsafe { p.copyFromBuffer(bOwner, 0, 0, 1, 1); } }", "NativeConstPtr cannot"),
            ("void main() { NativePtr p; unsafe { p.copyToBuffer(null, 0, 0, 0, 0); } }",
             "requires a strong NativeBuffer local"),
            ("void main() { NativePtr p; unsafe { p.copyToBuffer(); } }",
             "expects buffer, buffer offset"),
        ):
            source.write_text(DECL + body, encoding="utf-8")
            run(*command, success=False, contains=diagnostic)

        # Run through allocation tracking on success and each fatal path.
        source.write_text(DECL + copy_body, encoding="utf-8")
        run(*command)
        probe = TESTS / "memory/allocations/providers/allocation_probe.c"
        def build_copy_probe():
            if os.name == "nt":
                build_windows_executable(compiler, exe, [probe, provider], root, include_dirs=[root],
                                         extra_flags=["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS"])
            else:
                run(cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", exe, probe, provider, "-lm")
        build_copy_probe()
        if run(exe) != copy_expected:
            raise RuntimeError("pointer copy allocation probe failed")
        baseline = subprocess.run([str(exe), "count"], cwd=root, check=True,
                                  capture_output=True, text=True, timeout=120)
        count = re.search(r"allocation attempts (\d+)", baseline.stderr)
        if not count or not int(count[1]):
            raise RuntimeError(f"missing pointer copy allocation count: {baseline}")
        for failure in range(1, int(count[1]) + 1):
            result = subprocess.run([str(exe), str(failure)], cwd=root, capture_output=True, text=True, timeout=120)
            if result.returncode != 1 or not re.search(
                    r"MEO (object allocation|string allocation|native buffer allocation|exception storage) failed", result.stderr):
                raise RuntimeError(f"pointer copy allocation failure {failure}: {result.stderr}")
        # Directly exercise overlapping ranges without asking a C callee to
        # retain a call-scoped NativeBuffer address.
        overlap = root / "overlap.c"
        overlap.write_text('''
#define main generated_main
#include "program.c"
#undef main
int main(void) {
    unsigned char data[] = {1, 2, 3, 4, 5};
    MeoNativeBuffer buffer = {0};
    buffer.bytes = data; buffer.length = sizeof(data);
    meo_native_pointer_copy_to_buffer(data, &buffer, 1, 0, 5, 4);
    if (memcmp(data, (unsigned char[]){1, 1, 2, 3, 4}, 5)) return 1;
    meo_native_pointer_copy_from_buffer(data, &buffer, 1, 0, 5, 4);
    if (memcmp(data, (unsigned char[]){1, 2, 3, 4, 4}, 5)) return 2;
    return 0;
}
''', encoding="utf-8")
        if os.name == "nt":
            build_windows_executable(compiler, exe, [overlap, provider], root, include_dirs=[root])
        else:
            run(cc, "-std=c99", "-I", root, "-o", exe, overlap, provider, "-lm")
        run(exe)
        for arguments in (
            "-1, 0, 5, 1", "5, 0, 5, 1", "0, -1, 5, 1", "0, 0, -1, 0",
            "0, 0, 5, -1", "0, 5, 5, 1", "0, 1, 5, 5",
            "0, 9223372036854775807, 9223372036854775807, 1",
            "9223372036854775807, 0, 5, 1",
        ):
            for method in ("copyToBuffer", "copyFromBuffer"):
                source.write_text(DECL + "void main() { own NativeBuffer bOwner = new NativeBuffer(5); "
                                  "bOwner[0] = 99; unsafe { arm_byte_guard(); "
                                  f"bytes().{method}(bOwner, {arguments}); }} }}", encoding="utf-8")
                run(*command)
                build_copy_probe()
                result = subprocess.run([str(exe)], cwd=root, capture_output=True, text=True, timeout=120)
                if result.returncode != 1 or "MEO native pointer copy range out of bounds" not in result.stderr:
                    raise RuntimeError(f"invalid copy {arguments}: {result.returncode} {result.stderr}")
        for method, arguments in (("copyToBuffer", "0, 0, 1, 1"),
                                  ("copyFromBuffer", "0, 0, 1, 1"),
                                  ("copyToBuffer", "2, 0, 0, 0")):
            source.write_text(DECL + "void main() { own NativeBuffer bOwner = new NativeBuffer(1); "
                              f"NativePtr p; unsafe {{ p.{method}(bOwner, {arguments}); }} }}",
                              encoding="utf-8")
            run(*command)
            build_copy_probe()
            result = subprocess.run([str(exe)], cwd=root, capture_output=True, text=True, timeout=120)
            if result.returncode != 1 or "MEO native pointer copy range out of bounds" not in result.stderr:
                raise RuntimeError(f"invalid null copy: {result.returncode} {result.stderr}")

        app, first, second = (root / name / "main.meo" for name in ("app", "first", "second"))
        for path in (app, first, second):
            path.parent.mkdir()
        app.write_text("module app; import first; import second; void main() {}", encoding="utf-8")
        first.write_text('module first; extern "C" void shared(c_inout c_ptr c_int p);', encoding="utf-8")
        header.write_text("void shared(int **);\n", encoding="utf-8")
        for declaration, success in (("c_inout c_ptr c_int", True),
                                     ("c_in c_ptr c_int", False),
                                     ("c_inout const c_ptr c_int", False),
                                     ("c_inout c_ptr c_long", False),
                                     ("c_inout c_ptr c_int?", False)):
            second.write_text(f'module second; extern "C" void shared({declaration} p);', encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", header, app, generated,
                success=success, contains=None if success else "conflicting external declarations")
        print("PASS typed borrowed pointers")


if __name__ == "__main__":
    main()
