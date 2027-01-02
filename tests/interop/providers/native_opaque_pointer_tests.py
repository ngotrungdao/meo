#!/usr/bin/env python3
"""Regression probe for incomplete C tags and typed native ownership."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import tempfile

from tests.support.test_support import build_windows_coff_archive, build_windows_executable, run_command


FIXTURES = TESTS
DECL = "import std.console { print }; " + '''
extern "C" struct Handle;
extern "C" struct Other;
extern "C" struct Complete { c_int valueData as "value"; }
extern "C" c_owned Handle open_handle();
extern "C" const c_owned Handle open_const();
extern "C" void close_handle(c_inout Handle p);
extern "C" void close_const(c_in Handle p);
extern "C" c_int read_handle(c_in Handle p);
extern "C" void mutate_handle(c_inout Handle p);
extern "C" c_ptr Handle borrow_handle();
extern "C" const c_ptr Handle borrow_const();
extern "C" c_int check_ptr(c_ptr Handle p, const c_ptr Handle qValue);
extern "C" c_int out_handle(c_owned_out Handle p, c_int modeValue);
extern "C" c_int out_const(const c_owned_out Handle p);
extern "C" void slot(c_inout c_ptr Handle p);
extern "C" void close_other(c_inout Other p);
extern "C" void close_complete(c_inout Complete p);
extern "C" c_int nullable_handle(c_in Handle? p);
'''
HEADER = '''
struct Handle;
struct Other;
struct Complete { int value; };
struct Handle *open_handle(void);
const struct Handle *open_const(void);
void close_handle(struct Handle *);
void close_const(const struct Handle *);
int read_handle(const struct Handle *);
void mutate_handle(struct Handle *);
struct Handle *borrow_handle(void);
const struct Handle *borrow_const(void);
int check_ptr(struct Handle *, const struct Handle *);
int out_handle(struct Handle **, int);
int out_const(const struct Handle **);
void slot(struct Handle **);
void close_other(struct Other *);
void close_complete(struct Complete *);
int nullable_handle(const struct Handle *);
'''
PROVIDER = r'''
#include "api.h"
#include <stdlib.h>
#include <stdio.h>
struct Handle { int value; };
static struct Handle shared = { 7 };
static int live, installed;
static void check_leaks(void) { if (live) { fputs("native leak\n", stderr); _Exit(93); } }
struct Handle *open_handle(void) {
    if (!installed) { if (atexit(check_leaks)) abort(); installed = 1; }
    struct Handle *p = malloc(sizeof(*p));
    if (!p) abort();
    p->value = 11; ++live; return p;
}
const struct Handle *open_const(void) { return open_handle(); }
void close_handle(struct Handle *p) { if (!p || !live) abort(); --live; free(p); }
void close_const(const struct Handle *p) { close_handle((struct Handle *)p); }
int read_handle(const struct Handle *p) { return p->value; }
void mutate_handle(struct Handle *p) { ++p->value; }
struct Handle *borrow_handle(void) { return &shared; }
const struct Handle *borrow_const(void) { return &shared; }
int check_ptr(struct Handle *p, const struct Handle *q) {
    return p == q && (!p || p == &shared);
}
int out_handle(struct Handle **p, int mode) {
    if (!p || *p) abort(); *p = mode ? open_handle() : NULL; return -7;
}
int out_const(const struct Handle **p) {
    if (!p || *p) abort(); *p = open_const(); return -8;
}
void slot(struct Handle **p) { *p = &shared; }
void close_other(struct Other *p) { (void)p; abort(); }
void close_complete(struct Complete *p) { (void)p; abort(); }
int nullable_handle(const struct Handle *p) { return !p; }
'''
PROGRAM = '''
void main() { unsafe {
    NativePtr p = borrow_handle();
    NativeConstPtr qValue = borrow_const();
    print(check_ptr(p, qValue));
    print(check_ptr(null, null));
    NativePtr slotValue;
    slot(slotValue);
    print(check_ptr(slotValue, qValue));
    print(nullable_handle(null));
    Complete complete = Complete(42); print(complete.valueData);
    own NativeResource pOwner = new NativeResource(open_handle(), close_handle);
    print(read_handle(pOwner));
    mutate_handle(pOwner);
    print(read_handle(pOwner));
    pOwner.close(); pOwner.close();
    own NativeResource outOwner = new NativeResource(null, close_handle);
    print(out_handle(outOwner, 0)); print(outOwner.isOpen());
    print(out_handle(outOwner, 1)); print(read_handle(outOwner));
    own NativeResource constOwner = new NativeResource(open_const(), close_const);
    print(read_handle(constOwner));
    own NativeResource out_const = new NativeResource(null, close_const);
    print(out_const(out_const)); print(read_handle(out_const));
} }
'''
EXPECTED = "1\n1\n1\n1\n42\n11\n12\n-7\nfalse\n-7\n11\n11\n-8\n11"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-opaque-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider, archive = root / "api.h", root / "api.c", root / "api.a"
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")

        def checked(command):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status}\n{text}")
            return text

        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            checked([cc, "-c", provider, "-o", root / "api.o"])
            checked(["ar", "rcs", archive, root / "api.o"])

        command = [compiler, "--emit-c", "--c-header", header, source, output]

        def build(body):
            source.write_text(DECL + body, encoding="utf-8")
            checked(command)
            code = output.read_text(encoding="utf-8")
            if re.search(r"sizeof\s*\(\s*struct (Handle|Other)\s*\)|__meo_shadow_(Handle|Other)", code):
                raise RuntimeError("opaque tag was subjected to a layout check")
            if re.search(r"\*\s*\([^;\n]*struct Handle\s*\*", code):
                raise RuntimeError("opaque handle was dereferenced for validation")
            for pointer in ("struct Handle *", "const struct Handle *"):
                if pointer not in code:
                    raise RuntimeError(f"missing typed C pointer: {pointer}")
            if not re.search(r"meo_native_release_thunk_\d+\(void \*handle\) \{ close_handle\(\(struct Handle \*\)handle\);", code):
                raise RuntimeError("missing exact typed mutable release thunk")
            if not re.search(r"meo_native_release_thunk_\d+\(void \*handle\) \{ close_const\(\(const struct Handle \*\)handle\);", code):
                raise RuntimeError("missing exact typed const release thunk")
            exe = root / "probe.exe"
            if os.name == "nt":
                build_windows_executable(compiler, exe, [FIXTURES / "memory/allocations/providers/allocation_probe.c", archive],
                                         root, include_dirs=[root], extra_flags=["-DMEO_RUNTIME_VALIDATE"])
            else:
                checked([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", exe,
                         FIXTURES / "memory/allocations/providers/allocation_probe.c", archive, "-lm", "-pthread"])
            return exe

        exe = build(PROGRAM)
        status, text = run_command([exe], root)
        if status or text != EXPECTED:
            raise RuntimeError(f"opaque pointer result: {status}\n{text}")
        for failure in range(1, 200):
            status, text = run_command([exe, failure], root)
            if status == 0 and text == EXPECTED:
                break
            if status != 1 or not re.search(
                    r"MEO (object allocation|string allocation|native buffer allocation|out of memory)", text):
                raise RuntimeError(f"allocation failure {failure}: {status}\n{text}")
        else:
            raise RuntimeError("opaque pointer allocation sweep exceeded limit")

        # Header validation still checks exact pointer depth, qualifiers and
        # tag identity, including release functions and complete layouts.
        for right, wrong in (
            ("int out_handle(struct Handle **, int);", "int out_handle(const struct Handle **, int);"),
            ("int out_handle(struct Handle **, int);", "int out_handle(struct Handle *const *, int);"),
            ("int out_handle(struct Handle **, int);", "int out_handle(void **, int);"),
            ("void close_handle(struct Handle *);", "void close_handle(struct Other *);"),
            ("void close_const(const struct Handle *);", "void close_const(struct Handle *);"),
            ("struct Complete { int value; };", "struct Complete { long long value; };"),
        ):
            header.write_text(HEADER.replace(right, wrong))
            status, text = run_command(command, root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"header mismatch accepted: {wrong}\n{text}")
        header.write_text(HEADER)
        for declaration, body in (
            ("", "Handle valueData;"),
            ("", "Handle? valueData;"),
            ("", "own List<Handle> valuesOwner = new List<Handle>();"),
            ("", "Handle valueData = Handle();"),
            ("", "Handle();"),
            ("", "own Map<int64, Handle> valuesOwner = new Map<int64, Handle>();"),
            ("", "own Set<Handle> valuesOwner = new Set<Handle>();"),
            ("", "own List<Handle?> valuesOwner = new List<Handle?>();"),
            ("", "own List<weak Handle> valuesOwner = new List<weak Handle>();"),
            ("", "weak Handle valueView;"),
            ("class Container { Handle valueData; }", ""),
            ("class Container { static Handle valueData; }", ""),
            ("Handle bad() { return Handle(); }", ""),
            ("void bad(Handle valueData) {}", ""),
            ("void ignore<T>() {}", "ignore<Handle>();"),
            ('extern "C" Handle bad();', ""),
            ('extern "C" c_borrow Handle bad();', ""),
            ('extern "C" const c_borrow Handle bad();', ""),
            ('extern "C" void bad(Handle valueData);', ""),
            ('extern "C" void bad(c_in Handle[] valuesValue);', ""),
            ('extern "C" struct Container { Handle valueData as "value"; }', ""),
        ):
            source.write_text(DECL + declaration + "void main() { " + body + " }")
            status, text = run_command(command, root)
            if status == 0 or "opaque" not in text.lower():
                raise RuntimeError(f"opaque value not explicitly rejected: {declaration} {body}\n{text}")

        # Value uses preceding the explicit incomplete declaration must not
        # evade the semantic check simply because the tag was interned first.
        for prefix in ("void bad() { Handle valueData; }",
                       "void bad() { Handle? valueData; }",
                       "void bad(weak List<Handle> values) {}",
                       "class Container { Handle valueData; }",
                       "void ignore<T>() {} void bad() { ignore<Handle>(); }"):
            source.write_text(prefix + DECL + "void main() {}")
            status, text = run_command(command, root)
            if status == 0 or "opaque" not in text.lower():
                raise RuntimeError(f"forward opaque value accepted: {prefix}\n{text}")

        for operation, diagnostic in (
            ("own NativeResource pOwner = new NativeResource(open_handle(), close_other);", "matching pointer signature"),
            ("own NativeResource pOwner = new NativeResource(open_handle(), close_complete);", "matching pointer signature"),
            ("own NativeResource pOwner = new NativeResource(open_const(), close_handle);", "matching pointer signature"),
            ("own NativeResource pOwner = new NativeResource(open_const(), close_const); mutate_handle(pOwner);", "const"),
            ("own NativeResource pOwner = new NativeResource(null, close_other); out_handle(pOwner, 1);", "identical native pointee"),
            ("own NativeResource pOwner = new NativeResource(null, close_const); out_handle(pOwner, 1);", "identical native pointee"),
        ):
            source.write_text(DECL + "void main() { unsafe {" + operation + "} }")
            status, text = run_command(command, root)
            if status == 0 or diagnostic not in text:
                raise RuntimeError(f"opaque ownership mismatch accepted: {operation}\n{text}")

        # Keep both release thunks present while checking fatal cleanup and
        # exception unwinding with actual provider malloc/free, not sentinels.
        owners = '''
            own NativeResource pOwner = new NativeResource(null, close_handle);
            own NativeResource q = new NativeResource(open_const(), close_const);
        '''
        for operation, diagnostic in (
            ("out_handle(pOwner, 1); out_handle(pOwner, 1);", "already open"),
            ("out_handle(pOwner, 0); read_handle(pOwner);", "native resource is closed"),
        ):
            exe = build("void main() { unsafe {" + owners + operation + "} }")
            status, text = run_command([exe], root)
            if status != 1 or diagnostic not in text:
                raise RuntimeError(f"opaque fatal cleanup: {status}\n{text}")
        exe = build('''
            exception Problem { int64 codeValue; }
            void throwing() { unsafe { ''' + owners + '''
                out_handle(pOwner, 1); throw Problem(9);
            } }
            void main() { try { throwing(); } catch (Problem e) { print(e.codeValue); } }
        ''')
        status, text = run_command([exe], root)
        if status or text != "9":
            raise RuntimeError(f"opaque exception cleanup: {status}\n{text}")
        print(f"PASS opaque typed pointer ownership, header checks and allocation failures (1..{failure})")


if __name__ == "__main__":
    main()
