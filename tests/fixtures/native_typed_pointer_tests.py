#!/usr/bin/env python3
"""Explicit type-erased, non-owning C pointers preserve the declared ABI.

The provider keeps its static storage alive across calls. Unsafe users must
ensure its actual pointee type, constness, alignment, bounds and lifetime
after erasure; arguments must not be retained or freed by native callees.
Returning call-scoped argument storage through c_ptr is not permitted.
"""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from test_support import build_windows_executable
from native_struct_c_integer_tests import ALIASES


SCALARS = [
    ("int8", "int8_t"), ("int16", "int16_t"), ("int32", "int32_t"),
    ("int64", "int64_t"), ("uint8", "uint8_t"), ("uint16", "uint16_t"),
    ("uint32", "uint32_t"), ("uint64", "uint64_t"), ("float32", "float"),
    ("float64", "double"), ("bool", "_Bool"), ("char4", "uint32_t"),
] + [(vo, c) for vo, c, *_ in ALIASES]
DECL = '''
extern "C" struct Item { c_int v_number as "number"; }
extern "C" c_ptr c_int values();
extern "C" const c_ptr c_int readonly();
extern "C" c_ptr Item item();
extern "C" c_ptr c_int absent();
extern "C" c_int check(c_ptr c_int v_p, const c_ptr c_int v_q);
extern "C" c_int check_item(const c_ptr Item v_p);
extern "C" c_int check_null(c_ptr c_int v_p, const c_ptr Item v_q);
extern "C" void advance_storage();
extern "C" c_owned c_int open_owned();
extern "C" void release_owned(c_inout c_int v_p);
extern "C" c_int released();
'''
DECL += "".join(
    f'extern "C" const c_ptr {vo} get_{vo}(); '
    f'extern "C" c_int accept_{vo}(const c_ptr {vo} v_p);\n'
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
'''
HEADER += "".join(f"const {c} *get_{vo}(void); int accept_{vo}(const {c} *);\n"
                  for vo, c in SCALARS)
PROVIDER = '''
#include "api.h"
#include <stdlib.h>
static int data[] = {17, 18};
static const int ro = 41;
static struct Item obj = {29};
static int releases;
int *values(void) { return data; }
const int *readonly(void) { return &ro; }
struct Item *item(void) { return &obj; }
int *absent(void) { return NULL; }
int check(int *p, const int *q) { return p == data && q == &ro && p[1] == 18 && *q == 41; }
int check_item(const struct Item *p) { return p == &obj && p->number == 30; }
int check_null(int *p, const struct Item *q) { return !p && !q; }
void advance_storage(void) { ++obj.number; }
int *open_owned(void) { int *p = malloc(sizeof(*p)); if (!p) abort(); *p = 1; return p; }
void release_owned(int *p) { ++releases; free(p); }
int released(void) { return releases; }
'''
PROVIDER += "".join(
    f"static {c} scalar_{vo}; const {c} *get_{vo}(void) {{ return &scalar_{vo}; }} "
    f"int accept_{vo}(const {c} *p) {{ return p == &scalar_{vo}; }}\n"
    for vo, c in SCALARS)
BODY = '''
void main() {
    unsafe {
        NativePtr v_values = values();
        NativeConstPtr v_readonly = readonly();
        NativePtr v_item = item();
        NativePtr v_null = absent();
        print(v_null == null);
        print(check_null(null, null));
        print(check_null(v_null, null));
        advance_storage();
        print(check(v_values, v_readonly));
        print(check_item(v_item));
        {
            NativeResource s_owned = new NativeResource(open_owned(), release_owned);
            print(released());
        }
        print(released());
'''
BODY += "".join(f"        print(accept_{vo}(get_{vo}()));\n" for vo, _ in SCALARS)
BODY += "    }\n}\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="vo4-typed-pointers-") as directory:
        root = Path(directory)
        source, header, generated = (root / n for n in ("program.vo4", "api.h", "program.c"))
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
            build_windows_executable(compiler, exe, [generated, provider], root, include_dirs=[root])
        else:
            run(cc, "-std=c99", "-I", root, "-o", exe, generated, provider, "-lm")
        if run(exe) != ["true", "1", "1", "1", "1", "0", "1"] + ["1"] * len(SCALARS):
            raise RuntimeError("borrowed pointer identity, null or owner cleanup failed")

        for invalid in (
            HEADER.replace("int *values(void);", "long *values(void);"),
            HEADER.replace("const int *readonly(void);", "int *readonly(void);"),
            HEADER.replace("int check(int *, const int *);", "int check(const int *, const int *);"),
            HEADER.replace("const struct Item *);", "struct Item *);", 1),
            HEADER.replace("int *values(void);", "int **values(void);"),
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
            ("void main() { unsafe { NativePtr v_p = open_owned(); } }",
             "owned C pointer result requires a NativeResource constructor"),
            ("void main() { unsafe { NativeResource s_r = new NativeResource(values(), release_owned); } }",
             "requires a direct external factory call returning NativePtr or c_owned pointer"),
            ("void main() { unsafe { NativeResource s_r = new NativeResource(open_owned(), release_owned); "
             "check(s_r, readonly()); } }", "strong owner"),
            ('extern "C" c_ptr NativePtr bad(); void main() {}',
             "C pointer result requires a supported scalar or C struct type"),
            ('extern "C" void bad(c_ptr c_int? v_p); void main() {}',
             "c_ptr pointee cannot be nullable or an array"),
        )
        for body, diagnostic in cases:
            source.write_text(DECL + body, encoding="utf-8")
            run(*command, success=False, contains=diagnostic)
        print("PASS typed borrowed pointers")


if __name__ == "__main__":
    main()
