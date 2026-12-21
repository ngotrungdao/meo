#!/usr/bin/env python3
"""Explicit native ownership transfer with ordinary and borrowed arguments."""
import argparse
import os
from pathlib import Path
import re
import sys
import tempfile

from native_resource_tests import SCALARS
from test_support import build_windows_coff_archive, build_windows_executable, run_command

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = Path(__file__).resolve().parent
DECL = "import std.console { print }; " + '''
extern "C" struct Leaf { char4 v_ch as "ch"; }
extern "C" struct Item { char4 v_ch as "ch"; c_int v_mode as "mode"; Leaf v_leaf as "leaf"; }
extern "C" struct Other { char4 v_ch as "ch"; }
extern "C" struct Opaque;
extern "C" c_owned Item acquire(c_int v_mode);
extern "C" c_owned Item duplicate();
extern "C" const c_owned Item acquire_const(c_int v_mode);
extern "C" void release(c_inout Item v_p);
extern "C" void release_const(c_in Item v_p);
extern "C" bool queue_take(c_take_if_true Item v_p);
extern "C" bool queue_false(c_take_if_false Item v_p);
extern "C" bool queue_always(c_take_always Item v_p);
extern "C" void consume(c_take_always Item v_p);
extern "C" bool const_false(const c_take_if_false Item v_p);
extern "C" bool const_always(const c_take_always Item v_p);
extern "C" void const_consume(const c_take_always Item v_p);
extern "C" bool const_take(const c_take_if_true Item v_p);
extern "C" c_int inspect(c_in Item v_p);
extern "C" void finish();
extern "C" void release_other(c_inout Other v_p);
extern "C" void poison(nativeresource v_p);
extern "C" bool char4_false(c_take_if_true char4 v_p);
extern "C" bool mixed(cstring v_text, c_take_if_true Item v_p, c_inout char4 v_ch, c_in Item v_other, c_inout c_int[] v_values, c_int v_mode);
extern "C" c_int status_mixed(cstring v_text, c_take_if_nonzero Item v_p, c_inout char4 v_ch, c_in Item v_other, c_inout c_int[] v_values, c_int v_mode);
extern "C" bool late(c_take_if_true Item v_p, bool v_after);
extern "C" bool false_extra(c_int v_n, c_take_if_false Item v_p);
extern "C" void always_extra(c_int v_n, c_take_always Item v_p);
extern "C" NativePtr take_null(c_take_if_null Item v_p);
extern "C" NativeConstPtr take_nonnull(c_take_if_nonnull Item v_p);
extern "C" c_ptr Item typed_null(c_take_if_null Item v_p);
extern "C" const c_ptr Item typed_nonnull(const c_take_if_nonnull Item v_p);
extern "C" cstring text_nonnull(c_take_if_nonnull Item v_p);
extern "C" const c_borrow c_int borrowed_null(c_take_if_null Item v_p);
extern "C" c_borrow char4 borrowed_invalid(c_take_if_nonnull Item v_p);
extern "C" const c_borrow c_int pointer_mixed(cstring v_text, c_take_if_nonnull Item v_p, c_inout char4 v_ch, c_int v_after);
extern "C" c_int status_const(const c_take_if_zero Item v_p);
extern "C" c_int pair_status(c_take_if_zero Item v_a, c_take_if_nonzero Item v_b, c_take_always Item v_c, c_int v_result);
extern "C" void pair_void(c_take_always Item v_a, c_take_always Item v_b);
extern "C" c_owned Item pair_factory(c_take_if_null Item v_a, c_take_if_nonnull Item v_b, c_owned_out Item v_out, c_int v_result);
extern "C" bool pair_borrow(c_in Item v_b, c_take_if_true Item v_a, c_take_if_false Item v_c);
extern "C" bool pair_bool(c_take_if_true Item v_a, c_take_if_false Item v_b, bool v_result);
extern "C" cstring pair_text(c_take_if_null Item v_a, c_take_if_nonnull Item v_b, c_int v_result);
extern "C" c_borrow char4 pair_invalid(c_take_if_null Item v_a, c_take_if_nonnull Item v_b);
extern "C" c_ptr Item pair_pointer(c_take_if_null Item v_a, c_take_if_nonnull Item v_b, c_int v_result);
extern "C" c_int pair_literal(c_take_if_eq(42) Item v_a, c_take_if_ne(42) Item v_b, c_inout char4 v_ch, c_int v_result);
extern "C" int64 literal_min(const c_take_if_eq(-9223372036854775808) Item v_p, bool v_match);
extern "C" uint64 pair_max(c_take_if_eq(18446744073709551615) Item v_a, c_take_if_ne(18446744073709551615) Item v_b, bool v_match);
'''
HEADER = '''
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
struct Leaf { uint32_t ch; };
struct Item { uint32_t ch; int mode; struct Leaf leaf; };
struct Other { uint32_t ch; };
struct Opaque;
struct Item *acquire(int); const struct Item *acquire_const(int);
struct Item *duplicate(void);
void release(struct Item *); void release_const(const struct Item *);
_Bool queue_take(struct Item *); _Bool const_take(const struct Item *);
_Bool queue_false(struct Item *); _Bool queue_always(struct Item *);
void consume(struct Item *);
_Bool const_false(const struct Item *); _Bool const_always(const struct Item *);
void const_consume(const struct Item *);
int inspect(const struct Item *); void finish(void);
void release_other(struct Other *);
void poison(void *); _Bool char4_false(uint32_t *);
_Bool mixed(const char *, struct Item *, uint32_t *, const struct Item *, int *, int);
int status_mixed(const char *, struct Item *, uint32_t *, const struct Item *, int *, int);
_Bool late(struct Item *, _Bool);
_Bool false_extra(int, struct Item *); void always_extra(int, struct Item *);
void *take_null(struct Item *); const void *take_nonnull(struct Item *);
struct Item *typed_null(struct Item *); const struct Item *typed_nonnull(const struct Item *);
const char *text_nonnull(struct Item *);
const int *borrowed_null(struct Item *); uint32_t *borrowed_invalid(struct Item *);
const int *pointer_mixed(const char *, struct Item *, uint32_t *, int);
int status_const(const struct Item *);
int pair_status(struct Item *, struct Item *, struct Item *, int);
void pair_void(struct Item *, struct Item *);
struct Item *pair_factory(struct Item *, struct Item *, struct Item **, int);
_Bool pair_borrow(const struct Item *, struct Item *, struct Item *);
_Bool pair_bool(struct Item *, struct Item *, _Bool);
const char *pair_text(struct Item *, struct Item *, int);
uint32_t *pair_invalid(struct Item *, struct Item *);
struct Item *pair_pointer(struct Item *, struct Item *, int);
int pair_literal(struct Item *, struct Item *, uint32_t *, int);
int64_t literal_min(const struct Item *, _Bool);
uint64_t pair_max(struct Item *, struct Item *, _Bool);
int8_t literal_invalid(int8_t *);
uint8_t literal_invalid_unsigned(int8_t *);
'''
PROVIDER = r'''
#include "api.h"
static void *live[128], *pending;
static void mark(int c) {
    FILE *f = fopen("calls", "ab");
    if (!f || fputc(c, f) == EOF || fclose(f)) abort();
}
static void *opened(size_t size) {
    void *p = calloc(1, size); if (!p) abort();
    for (int i = 0; i < 128; ++i) if (!live[i]) {
        live[i] = p; mark('O'); return p;
    }
    abort();
}
static void freed(void *p, int event) {
    for (int i = 0; i < 128; ++i) if (live[i] == p) {
        live[i] = NULL; mark(event); free(p); return;
    }
    abort(); /* duplicate or foreign release */
}
struct Item *acquire(int mode) {
    struct Item *p = opened(sizeof(*p));
    p->ch = p->leaf.ch = 65; p->mode = mode; return p;
}
const struct Item *acquire_const(int mode) { return acquire(mode); }
struct Item *duplicate(void) {
    for (int i = 0; i < 128; ++i) if (live[i]) return live[i];
    abort();
}
void release(struct Item *p) { freed(p, 'V'); }
void release_const(const struct Item *p) { freed((void *)p, 'V'); }
void release_other(struct Other *p) { freed(p, 'V'); }
_Bool queue_take(struct Item *p) {
    mark('T');
    int mode = p->mode;
    if (mode == 0) { ++p->ch; return 0; }
    if (mode == 7 || mode == 8) {
        p->leaf.ch = 0xd800; /* only the nested scalar is invalid */
        if (mode == 8) { freed(p, 'C'); return 1; }
        return 0;
    }
    p->ch = 0xd800; /* must never be validated or read on true */
    if (mode == 1) { freed(p, 'C'); return 1; }
    if (mode == 2) { if (pending) abort(); pending = p; return 1; }
    return 0; /* invalid false-result mutation must be validated */
}
_Bool const_take(const struct Item *p) { mark('T'); freed((void *)p, 'C'); return 1; }
_Bool queue_false(struct Item *p) {
    mark('F');
    if (p->mode == 0 || p->mode == 3) {
        if (p->mode == 3) p->leaf.ch = 0xd800;
        freed(p, 'C'); return 0; /* false, despite consumption having succeeded */
    }
    if (p->mode == 2) p->leaf.ch = 0xd800;
    return 1; /* true, but ownership remains with Vo4 */
}
_Bool queue_always(struct Item *p) {
    mark('A'); p->ch = 0xd800; int result = p->mode;
    freed(p, 'C'); return result; /* either bool means consumed */
}
void consume(struct Item *p) { mark('D'); p->leaf.ch = 0xd800; freed(p, 'C'); }
_Bool const_false(const struct Item *p) { mark('F'); freed((void *)p, 'C'); return 0; }
_Bool const_always(const struct Item *p) { mark('A'); freed((void *)p, 'C'); return 0; }
void const_consume(const struct Item *p) { mark('D'); freed((void *)p, 'C'); }
int inspect(const struct Item *p) { mark('I'); return p->ch; }
void finish(void) { if (pending) { freed(pending, 'C'); pending = NULL; } }
void poison(void *p) { ((struct Item *)p)->ch = 0xd800; }
_Bool char4_false(uint32_t *p) { mark('T'); *p = 0xd800; return 0; }
_Bool mixed(const char *text, struct Item *p, uint32_t *ch,
            const struct Item *other, int *values, int mode) {
    if (!text || text[0] != 'h' || !other || other->ch != 65 || values[0] != 4) abort();
    mark('M'); values[0] = 9;
    if (mode == 2) *ch = 0xd800; else *ch = 66;
    if (p->mode) { freed(p, 'C'); return 1; }
    return 0;
}
int status_mixed(const char *text, struct Item *p, uint32_t *ch,
                 const struct Item *other, int *values, int mode) {
    if (!text || text[0] != 'h' || !other || other->ch != 65 || values[0] != 4) abort();
    int result = p->mode ? -1 : 0;
    mark('M'); values[0] = 9; *ch = mode ? 0xd800 : 66;
    if (result) freed(p, 'C');
    return result;
}
_Bool late(struct Item *p, _Bool after) { (void)p; (void)after; mark('L'); return 0; }
_Bool false_extra(int n, struct Item *p) { if (n != 7) abort(); return queue_false(p); }
void always_extra(int n, struct Item *p) { if (n != 7) abort(); consume(p); }
static int zero;
static uint32_t invalid = 0xd800;
/* Result storage is provider-owned and never aliases the transferred handle. */
void *take_null(struct Item *p) {
    mark('N'); if (p->mode == 0) { freed(p, 'C'); return NULL; }
    return &zero;
}
const void *take_nonnull(struct Item *p) {
    mark('P'); if (p->mode == 0) { freed(p, 'C'); return &zero; }
    return NULL;
}
struct Item *typed_null(struct Item *p) {
    mark('N'); if (p->mode == 0) { freed(p, 'C'); return NULL; }
    static struct Item result; return &result;
}
const struct Item *typed_nonnull(const struct Item *p) {
    mark('P'); if (p->mode == 0) { freed((void *)p, 'C'); static struct Item result; return &result; }
    return NULL;
}
const char *text_nonnull(struct Item *p) {
    mark('P'); if (p->mode == 0) { freed(p, 'C'); return "ok"; }
    return NULL;
}
const int *borrowed_null(struct Item *p) {
    mark('N'); if (p->mode == 0) { freed(p, 'C'); return NULL; }
    return &zero;
}
uint32_t *borrowed_invalid(struct Item *p) { mark('P'); freed(p, 'C'); return &invalid; }
const int *pointer_mixed(const char *text, struct Item *p, uint32_t *ch, int after) {
    if (!text || text[0] != 'h' || after != 7) abort();
    mark('M'); *ch = 66;
    if (p->mode == 0) { freed(p, 'C'); return &zero; }
    return NULL;
}
int status_const(const struct Item *p) { mark('S'); freed((void *)p, 'C'); return 0; }
int pair_status(struct Item *a, struct Item *b, struct Item *c, int result) {
    mark('Q'); if (!result) freed(a, 'C'); else freed(b, 'C');
    if (result == -7) a->leaf.ch = 0xd800;
    freed(c, 'C'); return result;
}
void pair_void(struct Item *a, struct Item *b) {
    mark('Q'); freed(a, 'C'); freed(b, 'C');
}
struct Item *pair_factory(struct Item *a, struct Item *b, struct Item **out, int result) {
    mark('Q'); if (result) freed(b, 'C'); else freed(a, 'C');
    *out = acquire(0);
    return result ? acquire(0) : NULL;
}
_Bool pair_borrow(const struct Item *b, struct Item *a, struct Item *c) {
    (void)b; (void)a; (void)c; mark('Q'); return 0;
}
_Bool pair_bool(struct Item *a, struct Item *b, _Bool result) {
    mark('Q'); freed(result ? a : b, 'C'); return result;
}
const char *pair_text(struct Item *a, struct Item *b, int result) {
    mark('Q'); freed(result ? b : a, 'C'); return result ? "ok" : NULL;
}
uint32_t *pair_invalid(struct Item *a, struct Item *b) {
    (void)a; mark('Q'); freed(b, 'C'); return &invalid;
}
struct Item *pair_pointer(struct Item *a, struct Item *b, int result) {
    static struct Item value;
    mark('Q'); freed(result ? b : a, 'C'); return result ? &value : NULL;
}
int pair_literal(struct Item *a, struct Item *b, uint32_t *ch, int result) {
    mark('Q'); freed(result == 42 ? a : b, 'C');
    *ch = result == -7 ? 0xd800 : 66;
    return result;
}
int64_t literal_min(const struct Item *p, _Bool match) {
    mark('Q'); if (match) freed((void *)p, 'C');
    return match ? INT64_MIN : -1;
}
uint64_t pair_max(struct Item *a, struct Item *b, _Bool match) {
    mark('Q'); freed(match ? a : b, 'C');
    return match ? UINT64_MAX : UINT64_C(2);
}
'''
# Cover all existing exact scalar pointee types, const and opaque pointers.
for vo, c in SCALARS + [("Opaque", "struct Opaque")]:
    size = "1" if vo == "Opaque" else f"sizeof({c})"
    init = "*p = 65;" if vo == "char4" else ""
    DECL += (f'extern "C" c_owned {vo} open_{vo}(); '
             f'extern "C" void close_{vo}(c_inout {vo} v_p); '
             f'extern "C" bool take_{vo}(c_take_if_true {vo} v_p);\n')
    HEADER += f'{c} *open_{vo}(void); void close_{vo}({c} *); _Bool take_{vo}({c} *);\n'
    PROVIDER += (f'{c} *open_{vo}(void) {{ {c} *p = opened({size}); {init} return p; }} '
                 f'void close_{vo}({c} *p) {{ freed(p, 86); }} '
                 f'_Bool take_{vo}({c} *p) {{ mark(84); freed(p, 67); return 1; }}\n')
# C integer aliases need these headers even where fixed-width types happen to alias.
HEADER = "#include <stddef.h>\n#include <stdint.h>\n" + HEADER

# Each provider returns a real C value, and frees only when the declared raw
# comparison matches. Include aliases whose widths differ across targets.
STATUS_TYPES = [
    ("int8", "int8_t"), ("int16", "int16_t"), ("int32", "int32_t"),
    ("int64", "int64_t"), ("uint8", "uint8_t"), ("uint16", "uint16_t"),
    ("uint32", "uint32_t"), ("uint64", "uint64_t"),
    ("c_int", "int"), ("c_size_t", "size_t"), ("c_long", "long"),
    ("c_unsigned_long", "unsigned long"), ("c_ptrdiff_t", "ptrdiff_t"),
    ("c_intptr_t", "intptr_t"), ("c_uintptr_t", "uintptr_t"),
    ("c_char", "char"), ("c_signed_char", "signed char"),
    ("c_unsigned_char", "unsigned char"), ("c_short", "short"),
    ("c_unsigned_short", "unsigned short"), ("c_unsigned_int", "unsigned int"),
    ("c_long_long", "long long"), ("c_unsigned_long_long", "unsigned long long"),
    ("c_intmax_t", "intmax_t"), ("c_uintmax_t", "uintmax_t"),
]
for vo, c in STATUS_TYPES:
    for policy in ("zero", "nonzero"):
        name = f"status_{vo}_{policy}"
        DECL += f'extern "C" {vo} {name}(c_take_if_{policy} Item v_p);\n'
        HEADER += f'{c} {name}(struct Item *);\n'
        # -1 is converted by C to the unsigned maximum for unsigned results.
        condition = "p->mode == 0" if policy == "zero" else "p->mode != 0"
        PROVIDER += (f'{c} {name}(struct Item *p) {{ int mode = p->mode; mark(83); '
                     f'if ({condition}) freed(p, 67); return mode ? ({c})-1 : 0; }}\n')

OWNER = "NativeResource s_item = new NativeResource(acquire(MODE), release);"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true",
                        help="also run the targeted Linux AddressSanitizer probe")
    args = parser.parse_args()
    if args.asan and not sys.platform.startswith("linux"):
        parser.error("--asan requires Linux Clang or GCC with AddressSanitizer")
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-transfer-") as directory:
        root = Path(directory)
        source, output = root / "program.vo4", root / "program.c"
        header, provider, archive = root / "api.h", root / "api.c", root / "api.a"
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")

        def checked(command):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status}\n{text}")
            return text

        def cbuild(exe, inputs, includes=(), flags=()):
            if os.name == "nt":
                build_windows_executable(compiler, exe, inputs, root,
                                         include_dirs=includes, extra_flags=flags)
            else:
                checked([cc, "-std=c99", *flags,
                         *(x for path in includes for x in ("-I", path)),
                         "-o", exe, *inputs, "-lm", "-pthread"])

        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            checked([cc, "-std=c99", "-c", provider, "-o", root / "api.o"])
            checked(["ar", "rcs", archive, root / "api.o"])

        def emit(program, error=None):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if error:
                if status == 0 or error not in text:
                    raise RuntimeError(f"expected {error}:\n{program}\n{text}")
            elif status:
                raise RuntimeError(f"emit failed: {text}")

        def build(body, expected_transfers, expected_void_transfers=0, expected_pointer_transfers=0,
                  expected_integer_transfers=0):
            emit(DECL + body)
            code = output.read_text(encoding="utf-8")
            old_calls = re.findall(r"    _Bool (vo_native_take_result_\d+) = [^\n]+;\n"
                                   r"    if \(\1\) vo_native_resource_consumed\(\w+\);\n", code)
            false_calls = re.findall(r"    _Bool (vo_native_take_result_\d+) = [^\n]+;\n"
                                     r"    if \(!\(\1\)\) vo_native_resource_consumed\(\w+\);\n", code)
            bool_total = code.count("_Bool vo_native_take_result_")
            always_direct = len(re.findall(
                r"    _Bool (vo_native_take_result_\d+) = [^\n]+;\n"
                r"    if \(1\) vo_native_resource_consumed\(\w+\);\n", code))
            void_direct = len(re.findall(
                r"    [A-Za-z_]\w*\([^\n]*\);\n"
                r"    if \(1\) vo_native_resource_consumed\(\w+\);\n", code))
            pointer_direct = len(re.findall(
                r"    (?:const )?(?:void|char|int|uint32_t|struct Item) \*+\s*"
                r"(vo_native_take_result_\d+) = [^\n]+;\n"
                r"    if \((?:!\(\1\)|\(\1 != NULL\))\) vo_native_resource_consumed\(\w+\);\n", code))
            integer_direct = len(re.findall(
                r"    [^\n;]+ (vo_native_take_result_\d+) = [^\n]+;\n"
                r"    if \(\(\1 (?:==|!=) 0\)\) vo_native_resource_consumed\(\w+\);\n", code))
            if (bool_total != expected_transfers or
                    len(old_calls) + len(false_calls) + always_direct != bool_total or
                    void_direct != expected_void_transfers or
                    pointer_direct != expected_pointer_transfers or
                    integer_direct != expected_integer_transfers):
                raise RuntimeError(f"expected {expected_transfers} immediate transfer clears, "
                                   f"and {expected_void_transfers} void clears, found "
                                   f"{old_calls + false_calls} conditional and {always_direct} "
                                   f"always bool, {void_direct} void; every transfer must clear "
                                   "immediately according to its raw policy")
            exe = root / "probe.exe"
            cbuild(exe, [FIXTURES / "allocation_probe.c", archive], [root],
                   ["-DVO4_RUNTIME_VALIDATE"])
            return exe

        def run(exe, failure=None):
            status, text = run_command([exe] + ([] if failure is None else [failure]), root)
            marker = root / "calls"
            events = marker.read_text() if marker.exists() else ""
            marker.unlink(missing_ok=True)
            # Provider checks pointer identity; this additionally checks leaks.
            if events.count("O") != events.count("V") + events.count("C"):
                raise RuntimeError(f"native leak {events}: {status}\n{text}")
            if "allocation accounting" in text or "untracked" in text:
                raise RuntimeError(f"runtime allocation leak: {status}\n{text}")
            return status, text, events

        def sweep(exe, expected, expected_events=None):
            for failure in range(0, 100):
                status, text, events = run(exe, failure)
                if status == 0:
                    if text != expected:
                        raise RuntimeError(f"unexpected success output: {text}")
                    if expected_events is not None and events != expected_events:
                        raise RuntimeError(f"unexpected provider events: {events}, expected {expected_events}")
                    if failure:
                        return
                elif status != 1 or not re.search(
                        r"VO4 (object allocation|string allocation|exception storage|out of memory|native array allocation|embedded list allocation)", text):
                    raise RuntimeError(f"allocation {failure}: {status}\n{text}")
            raise RuntimeError("allocation sweep did not complete")

        program = DECL + '''
exception Problem { int64 v_code; }
void exercise(int64 v_mode) { unsafe {
''' + OWNER.replace("MODE", "v_mode") + '''
    print(queue_take(transfer s_item));
    print(s_item.isOpen());
    if (s_item.isOpen()) { print(inspect(s_item)); }
    finish(); s_item.close(); s_item.close();
} }
void thrown(int64 v_mode) { unsafe {
''' + OWNER.replace("MODE", "v_mode") + '''
    queue_take(transfer s_item); throw Problem(7);
} }
void main() {
    exercise(0); exercise(1); exercise(2);
    try { thrown(0); } catch (Problem v_e) { print(v_e.v_code); }
    try { thrown(1); } catch (Problem v_after) { print(v_after.v_code); }
    unsafe {
        NativeResource s_const = new NativeResource(acquire_const(1), release_const);
        print(const_take(transfer s_const)); print(s_const.isOpen());
    }
''' + "".join(
    f'unsafe {{ NativeResource s_{vo} = new NativeResource(open_{vo}(), close_{vo}); '
    f'print(take_{vo}(transfer s_{vo})); print(s_{vo}.isOpen()); }}\n'
    for vo, _ in SCALARS + [("Opaque", "struct Opaque")]) + "}"
        exe = build(program[len(DECL):], len(SCALARS) + 4)
        expected = ("false\ntrue\n66\ntrue\nfalse\ntrue\nfalse\n7\n7\ntrue\nfalse"
                    + "\ntrue\nfalse" * (len(SCALARS) + 1))
        sweep(exe, expected)

        status_body, status_expected, status_events = [], [], []
        for vo, c in STATUS_TYPES:
            for policy in ("zero", "nonzero"):
                for mode in (0, 1):
                    taken = (mode == 0) == (policy == "zero")
                    item = f"s_status_{len(status_body)}"
                    status_body.append(("{ " + OWNER.replace("MODE", str(mode)) +
                                       f"status_{vo}_{policy}(transfer s_item); "
                                       "print(s_item.isOpen()); }").replace("s_item", item))
                    status_expected.append(str(not taken).lower())
                    status_events.append("OS" + ("C" if taken else "V"))
        exe = build("void main() { unsafe {" + "".join(status_body) + "} }", 0,
                    expected_integer_transfers=len(status_body))
        status, text, events = run(exe)
        if status or text != "\n".join(status_expected) or events != "".join(status_events):
            raise RuntimeError(f"integer status matrix: {status} {events}\n{text}")
        for vo, expected in (("int64", "-1"), ("uint64", "18446744073709551615")):
            exe = build("void main() { unsafe {" + OWNER.replace("MODE", "1") +
                        f"print(status_{vo}_nonzero(transfer s_item)); "
                        "print(s_item.isOpen()); } }", 0, expected_integer_transfers=1)
            sweep(exe, expected + "\nfalse", "OSC")
        exe = build('void main() { unsafe { NativeResource s_item = '
                    'new NativeResource(acquire_const(0), release_const); '
                    'status_const(transfer s_item); print(s_item.isOpen()); } }',
                    0, expected_integer_transfers=1)
        sweep(exe, "false", "OSC")

        # Model a wider native result, not a real wider ABI. Both the exact raw
        # temporary and the checked conversion accept the simulated wide type.
        feature = root / "transfer-wide-feature.c"
        feature.write_text("#if defined(__SIZEOF_INT128__)\nint main(void){return 0;}\n"
                           "#else\nint main(void){return 1;}\n#endif\n")
        feature_exe = root / "transfer-wide-feature.exe"
        cbuild(feature_exe, [feature])
        supported, _ = run_command([feature_exe], root)
        if supported == 0:
            for policy in ("zero", "nonzero"):
                emit(DECL + "void main() { unsafe {" + OWNER.replace("MODE", "1") +
                     f"status_c_size_t_{policy}(transfer s_item); }} }}")
                code = output.read_text(encoding="utf-8")
                signature = "static uint64_t vo_native_size_result(size_t value) {\n#if SIZE_MAX > UINT64_MAX"
                replacement = "static uint64_t vo_native_size_result(unsigned __int128 value) {\n#if 1"
                pattern = rf"size_t (vo_native_take_result_\d+) = (status_c_size_t_{policy}\([^\n;]+\));"
                code, count = re.subn(pattern,
                    r"unsigned __int128 \1 = (\2, ((unsigned __int128)UINT64_MAX + 1));", code)
                if count != 1 or code.count(signature) != 1:
                    raise RuntimeError("could not model wide transfer result")
                output.write_text(code.replace(signature, replacement, 1), encoding="utf-8")
                exe = root / "wide-transfer.exe"
                cbuild(exe, [FIXTURES / "allocation_probe.c", archive], [root],
                       ["-DVO4_RUNTIME_VALIDATE"])
                status, text, events = run(exe)
                expected_events = "OS" + ("V" if policy == "zero" else "C")
                if status != 1 or "c_size_t result out of range" not in text or events != expected_events:
                    raise RuntimeError(f"wide transfer {policy}: {status} {events}\n{text}")
        else:
            print("SKIP simulated wide transfer result: no __int128")

        # Raw true/false values carry no universal success meaning. The
        # binding policy alone determines which outcome consumes the owner.
        policy_program = '''
exception PolicyError { int64 v_code; }
void main() { unsafe {
    NativeResource s_false0 = new NativeResource(acquire(0), release);
    print(queue_false(transfer s_false0)); print(s_false0.isOpen());
    NativeResource s_false1 = new NativeResource(acquire(1), release);
    print(queue_false(transfer s_false1)); print(s_false1.isOpen());
    NativeResource s_always0 = new NativeResource(acquire(0), release);
    print(queue_always(transfer s_always0)); print(s_always0.isOpen());
    NativeResource s_always1 = new NativeResource(acquire(1), release);
    print(queue_always(transfer s_always1)); print(s_always1.isOpen());
    NativeResource s_void = new NativeResource(acquire(0), release);
    consume(transfer s_void); print(s_void.isOpen());
    try {
        NativeResource s_throw = new NativeResource(acquire(0), release);
        queue_always(transfer s_throw); throw PolicyError(9);
    } catch (PolicyError v_e) { print(v_e.v_code); }
    NativeResource s_const_false = new NativeResource(acquire_const(0), release_const);
    print(const_false(transfer s_const_false)); print(s_const_false.isOpen());
    NativeResource s_const_always = new NativeResource(acquire_const(0), release_const);
    print(const_always(transfer s_const_always)); print(s_const_always.isOpen());
    NativeResource s_const_void = new NativeResource(acquire_const(0), release_const);
    const_consume(transfer s_const_void); print(s_const_void.isOpen());
} }
'''
        exe = build(policy_program, 7, 2)
        sweep(exe, "false\nfalse\ntrue\ntrue\nfalse\nfalse\ntrue\nfalse\nfalse\n"
                   "9\nfalse\nfalse\nfalse\nfalse\nfalse",
              "OFC" "OF" "OAC" "OAC" "ODC" "OAC" "OFC" "OAC" "ODC" "V")

        # Both outcomes of each contract, with C freeing on transfer and
        # provider-owned result storage.  A borrowed integer zero is not NULL.
        for name, result_type, policy, const_owner in (
            ("take_null", "NativePtr", "null", False),
            ("take_nonnull", "NativeConstPtr", "nonnull", False),
            ("typed_null", "NativePtr", "null", False),
            ("typed_nonnull", "NativeConstPtr", "nonnull", True),
            ("text_nonnull", "NativeConstPtr", "nonnull", False),
            ("borrowed_null", "int64?", "null", False),
        ):
            for mode in (0, 1):
                owner = ("NativeResource s_item = new NativeResource(acquire_const(MODE), release_const);"
                         if const_owner else OWNER).replace("MODE", str(mode))
                is_null = (mode == 0) == (policy == "null")
                exe = build("void main() { unsafe {" + owner +
                            f" {result_type} v_result = {name}(transfer s_item);"
                            "print(v_result == null); print(s_item.isOpen());"
                            "s_item.close(); s_item.close(); } }", 0, 0, 1)
                expected = f"{str(is_null).lower()}\n{str(mode != 0).lower()}"
                events = "O" + ("N" if policy == "null" else "P") + ("C" if mode == 0 else "V")
                sweep(exe, expected, events)
        exe = build("void main() { unsafe {" + OWNER.replace("MODE", "0") +
                    "borrowed_invalid(transfer s_item); } }", 0, 0, 1)
        status, text, events = run(exe)
        if status != 1 or "invalid Unicode scalar" not in text or events != "OPC":
            raise RuntimeError(f"borrowed result fatal after transfer: {status} {events}\n{text}")
        for mode, expected, events in ((0, "1\n2\ntrue\nfalse\nB", "OMC"),
                                       (1, "1\n2\ntrue\ntrue\nB", "OMV")):
            exe = build('''string first_pointer() { print(1); return "hello"; }
                int64 last_pointer() { print(2); return 7; }
                void main() { unsafe {''' + OWNER.replace("MODE", str(mode)) + '''
                char4 v_ch = 'A';
                int64? v_result = pointer_mixed(first_pointer(), transfer s_item, v_ch, last_pointer());
                print((v_result ?? 0) == 0); print(s_item.isOpen()); print(v_ch);
                } }''', 0, 0, 1)
            sweep(exe, expected, events)
        exe = build('''exception PointerError { int64 v_code; }
            int64 pointer_fail() { throw PointerError(7); }
            void main() { unsafe {''' + OWNER.replace("MODE", "0") + '''
                char4 v_ch = 'A';
                try { pointer_mixed("hello", transfer s_item, v_ch, pointer_fail()); }
                catch (PointerError v_e) { print(v_e.v_code); }
                print(s_item.isOpen());
            } }''', 0, 0, 1)
        sweep(exe, "7\ntrue", "OV")

        mixed_setup = '''
            NativeResource s_item = new NativeResource(acquire(MODE), release);
            NativeResource s_other = new NativeResource(acquire(0), release);
            char4 v_ch = 'A';
            List<int64> s_values = new List<int64>(); s_values.add(4);
        '''
        for mode, expected, events in (
            (0, "false\ntrue\nB\n9", "OOMVV"),
            (1, "true\nfalse\nB\n9", "OOMCV"),
        ):
            exe = build("void main() { unsafe {" + mixed_setup.replace("MODE", str(mode)) + '''
                print(mixed("hello", transfer s_item, v_ch, s_other, s_values, 0));
                print(s_item.isOpen()); print(v_ch); print(s_values[0]);
            } }''', 1)
            sweep(exe, expected, events)
        for mode in (0, 1):
            for fatal in (0, 1):
                exe = build("void main() { unsafe {" + mixed_setup.replace("MODE", str(mode)) +
                            f'status_mixed("hello", transfer s_item, v_ch, s_other, s_values, {fatal}); '
                            "print(s_item.isOpen()); print(v_ch); print(s_values[0]); } }",
                            0, expected_integer_transfers=1)
                events = "OOM" + ("C" if mode else "V") + "V"
                if fatal:
                    status, text, actual = run(exe)
                    if status != 1 or "invalid Unicode scalar" not in text or actual != events:
                        raise RuntimeError(f"integer mixed fatal: {status} {actual}\n{text}")
                else:
                    sweep(exe, f"{str(mode == 0).lower()}\nB\n9", events)
        exe = build('''string first_arg() { print(1); return "hello"; }
            int64 last_arg() { print(2); return 0; }
            void main() { unsafe {''' + mixed_setup.replace("MODE", "0") + '''
                print(mixed(first_arg(), transfer s_item, v_ch, s_other, s_values, last_arg()));
            } }''', 1)
        sweep(exe, "1\n2\nfalse", "OOMVV")
        for mode, events in ((0, "OOMVV"), (1, "OOMCV")):
            exe = build("void main() { unsafe {" + mixed_setup.replace("MODE", str(mode)) + '''
                mixed("hello", transfer s_item, v_ch, s_other, s_values, 2);
            } }''', 1)
            status, text, actual = run(exe)
            if status != 1 or "invalid Unicode scalar" not in text or actual != events:
                raise RuntimeError(f"mixed fatal {mode}: {status} {actual}\n{text}")
        exe = build('''void main() { unsafe {
            NativeResource s_item = new NativeResource(acquire(0), release);
            NativeResource s_other = new NativeResource(duplicate(), release);
            char4 v_ch = 'A'; List<int64> s_values = new List<int64>(); s_values.add(4);
            mixed("hello", transfer s_item, v_ch, s_other, s_values, 0);
        } }''', 1)
        status, text, events = run(exe)
        if status != 1 or "native transfer aliases another resource" not in text or events != "OV":
            raise RuntimeError(f"duplicate owner alias: {status} {events}\n{text}")
        exe = build('''exception Problem { int64 v_code; }
            int64 fail_arg() { throw Problem(7); }
            void main() { unsafe {''' + OWNER.replace("MODE", "0") + '''
                try { late(transfer s_item, fail_arg() == 0); }
                catch (Problem v_e) { print(v_e.v_code); }
                print(s_item.isOpen());
            } }''', 1)
        sweep(exe, "7\ntrue", "OV")
        exe = build('''void main() { unsafe {
            NativeResource s_a = new NativeResource(acquire(0), release);
            NativeResource s_b = new NativeResource(acquire(0), release);
            print(false_extra(7, transfer s_a)); print(s_a.isOpen());
            always_extra(7, transfer s_b); print(s_b.isOpen());
        } }''', 1, 1)
        sweep(exe, "false\nfalse\nfalse", "OOFCDC")
        exe = build("void main() { unsafe {" + OWNER.replace("MODE", "1") + '''
            late(transfer s_item, queue_take(transfer s_item));
        } }''', 2)
        status, text, events = run(exe)
        if status != 1 or "resource is closed" not in text or events != "OTC":
            raise RuntimeError(f"late transfer check: {status} {events}\n{text}")

        for name, call, mode, event, bool_count, void_count in (
            ("closed-false", "queue_false(transfer s_item);", 0, "OV", 1, 0),
            ("closed-always", "queue_always(transfer s_item);", 0, "OV", 1, 0),
            ("closed-void", "consume(transfer s_item);", 0, "OV", 0, 1),
        ):
            exe = build("void main() { unsafe {" + OWNER.replace("MODE", "0") +
                        "bool v_close = true; if (v_close) { s_item.close(); } " + call + "} }", bool_count, void_count)
            status, text, actual = run(exe)
            if status != 1 or "resource is closed" not in text or actual != event:
                raise RuntimeError(f"{name}: {status} {actual}\n{text}")
        # Retained false-policy true must recursively validate; disowned
        # false and every always outcome must not dereference invalidated C
        # memory, including nested char4.
        for call, mode, expected_error, events in (
            ("queue_false(transfer s_item);", 2, "invalid Unicode scalar", "OFTV"),
            ("queue_false(transfer s_item);", 3, None, "OFC"),
            ("queue_always(transfer s_item);", 0, None, "OAC"),
            ("queue_always(transfer s_item);", 1, None, "OAC"),
            ("consume(transfer s_item);", 0, None, "ODC"),
        ):
            is_void = call.startswith("consume")
            exe = build("void main() { unsafe {" + OWNER.replace("MODE", str(mode)) +
                        call + "} }", 0 if is_void else 1, 1 if is_void else 0)
            status, text, actual = run(exe)
            if expected_error:
                if status != 1 or expected_error not in text or actual != "OFV":
                    raise RuntimeError(f"retained false mutation: {status} {actual}\n{text}")
            elif status or actual != events:
                raise RuntimeError(f"disowned validation {call}: {status} {actual}\n{text}")

        # Fail before C, on false, and after true. True deliberately leaves
        # invalid char4 then frees immediately: no post-call read is legal.
        for mode, operation, error, events, count in (
            (0, "bool v_close = true; if (v_close) { s_item.close(); } queue_take(transfer s_item);", "resource is closed", "OV", 1),
            (1, "queue_take(transfer s_item); inspect(s_item);", "resource is closed", "OTC", 1),
            (1, "queue_take(transfer s_item); queue_take(transfer s_item);", "resource is closed", "OTC", 2),
            (3, "queue_take(transfer s_item);", "invalid Unicode scalar", "OTV", 1),
            (7, "queue_take(transfer s_item);", "invalid Unicode scalar", "OTV", 1),
            (0, "poison(s_item); queue_take(transfer s_item);", "invalid Unicode scalar", "OV", 1),
            (0, "NativeBuffer s_b = new NativeBuffer(1); print(s_b[2]);", "bounds", "OV", 0),
            (0, "queue_take(transfer s_item); NativeBuffer s_b = new NativeBuffer(1); print(s_b[2]);", "bounds", "OTV", 1),
            (1, "queue_take(transfer s_item); NativeBuffer s_b = new NativeBuffer(1); print(s_b[2]);", "bounds", "OTC", 1),
            (8, "queue_take(transfer s_item); NativeBuffer s_b = new NativeBuffer(1); print(s_b[2]);", "bounds", "OTC", 1),
        ):
            exe = build("void main() { unsafe {" + OWNER.replace("MODE", str(mode)) + operation + "} }", count)
            status, text, actual = run(exe)
            if status != 1 or error not in text or actual != events:
                raise RuntimeError(f"fatal {operation}: {status} {actual}\n{text}")
        exe = build('''void main() { unsafe {
            NativeResource s_ch = new NativeResource(open_char4(), close_char4);
            char4_false(transfer s_ch);
        } }''', 1)
        status, text, events = run(exe)
        if status != 1 or "invalid Unicode scalar" not in text or events != "OTV":
            raise RuntimeError(f"scalar false validation: {status} {events}\n{text}")

        # A true result may have freed a struct whose *nested* char4 is now
        # invalid. No recursive validation or Vo4 release is legal afterwards.
        # Normal Vo4 named calls remain supported, including a transfer call
        # as the value of a named argument (the C call itself is positional).
        for mode, expected, events in (
            (0, "false\ntrue", "OTV"),
            (8, "true\nfalse", "OTC"),
        ):
            exe = build('bool keep({required bool v_taken}) { return v_taken; } '
                        'void main() { unsafe {' + OWNER.replace("MODE", str(mode)) + '''
                print(keep(v_taken = queue_take(transfer s_item)));
                print(s_item.isOpen()); s_item.close(); s_item.close();
            } }''', 1)
            sweep(exe, expected, events)

        if args.asan:
            check_asan(root, emit, cbuild, run, provider)

        def multi(body):
            emit(DECL + body)
            exe = root / "multi.exe"
            cbuild(exe, [FIXTURES / "allocation_probe.c", archive], [root],
                   ["-DVO4_RUNTIME_VALIDATE"])
            return exe

        owners = (OWNER.replace("s_item", "s_a").replace("MODE", "0") +
                  OWNER.replace("s_item", "s_b").replace("MODE", "0") +
                  OWNER.replace("s_item", "s_c").replace("MODE", "0"))
        for result in (42, -1):
            exe = multi("void main() { unsafe {" + owners +
                       "char4 v_ch = 'A'; "
                       f"print(pair_literal(transfer s_a, transfer s_b, v_ch, {result}));"
                       "print(s_a.isOpen()); print(s_b.isOpen()); print(v_ch); } }")
            sweep(exe, f"{result}\n{str(result != 42).lower()}\n"
                      f"{str(result == 42).lower()}\nB")
        exe = multi("void main() { unsafe {" + owners +
                   "char4 v_ch = 'A'; pair_literal(transfer s_a, transfer s_b, v_ch, -7); } }")
        status, text, events = run(exe)
        if status != 1 or "invalid Unicode scalar" not in text or events.count("C") != 1:
            raise RuntimeError(f"literal transfer fatal cleanup: {status} {events}\n{text}")
        for match in (False, True):
            value = str(match).lower()
            exe = multi("void main() { unsafe {"
                       "NativeResource s_item = new NativeResource(acquire_const(0), release_const);"
                       f"literal_min(transfer s_item, {value}); print(s_item.isOpen()); }} }}")
            sweep(exe, str(not match).lower())
            exe = multi("void main() { unsafe {" + owners +
                       f"pair_max(transfer s_a, transfer s_b, {value});"
                       "print(s_a.isOpen()); print(s_b.isOpen()); } }")
            sweep(exe, f"{str(not match).lower()}\n{str(match).lower()}")
        for result in (0, 1):
            expected_pair = f"{str(result != 0).lower()}\n{str(result == 0).lower()}"
            exe = multi("void main() { unsafe {" + owners +
                        f"print(pair_bool(transfer s_a, transfer s_b, {str(bool(result)).lower()}));"
                        "print(s_a.isOpen()); print(s_b.isOpen()); } }")
            sweep(exe, f"{str(bool(result)).lower()}\n"
                       f"{str(result == 0).lower()}\n{str(result != 0).lower()}")
            for name in ("pair_text", "pair_pointer"):
                exe = multi("void main() { unsafe {" + owners +
                            f"{'NativeConstPtr' if name == 'pair_text' else 'NativePtr'} "
                            f"v_p = {name}(transfer s_a, transfer s_b, {result});"
                            "print(s_a.isOpen()); print(s_b.isOpen()); } }")
                sweep(exe, expected_pair)
            exe = multi("int64 side() { print(7); return " + str(result) + "; } "
                        "void main() { unsafe {" + owners +
                        "print(pair_status(transfer s_a, transfer s_b, transfer s_c, side()));"
                        "print(s_a.isOpen()); print(s_b.isOpen()); print(s_c.isOpen()); } }")
            sweep(exe, f"7\n{result}\n{str(result != 0).lower()}\n"
                       f"{str(result == 0).lower()}\nfalse")
            exe = multi("void main() { unsafe {" + owners +
                        "NativeResource s_out = new NativeResource(null, release);"
                        "NativeResource s_result = new NativeResource("
                        f"pair_factory(transfer s_a, transfer s_b, s_out, {result}), release);"
                        "print(s_a.isOpen()); print(s_b.isOpen()); print(s_out.isOpen());"
                        "print(s_result.isOpen()); } }")
            sweep(exe, f"{str(result != 0).lower()}\n{str(result == 0).lower()}\n"
                       f"true\n{str(result != 0).lower()}")
        exe = multi("void main() { unsafe {" + owners +
                    "pair_void(transfer s_a, transfer s_b);"
                    "print(s_a.isOpen()); print(s_b.isOpen()); } }")
        sweep(exe, "false\nfalse")
        exe = multi("void main() { unsafe {" + owners +
                    "pair_status(transfer s_a, transfer s_b, transfer s_c, -7); } }")
        status, text, events = run(exe)
        if status != 1 or "invalid Unicode scalar" not in text or events.count("C") != 2:
            raise RuntimeError(f"multiple retained validation: {status} {events}\n{text}")
        exe = multi("void main() { unsafe {" + owners +
                    "pair_invalid(transfer s_a, transfer s_b); } }")
        status, text, events = run(exe)
        if status != 1 or "invalid Unicode scalar" not in text or events.count("C") != 1:
            raise RuntimeError(f"multiple borrowed result validation: {status} {events}\n{text}")
        exe = multi("exception Stop { int64 v_code; } "
                    "int64 later() { throw Stop(8); } "
                    "void main() { unsafe {" + owners +
                    "try { pair_status(transfer s_a, transfer s_b, transfer s_c, later()); } "
                    "catch (Stop v_e) { print(v_e.v_code); } "
                    "print(s_a.isOpen()); print(s_b.isOpen()); print(s_c.isOpen()); } }")
        sweep(exe, "8\ntrue\ntrue\ntrue", "OOOVVV")
        # All argument orders, including duplicate borrowed owners, must fail
        # before native entry and cleanup each actual handle once.
        for call in ("pair_borrow(s_a, transfer s_b, transfer s_c);",
                     "pair_borrow(s_c, transfer s_b, transfer s_a);",
                     "pair_borrow(s_b, transfer s_a, transfer s_c);"):
            setup = (OWNER.replace("s_item", "s_a").replace("MODE", "0") +
                     "NativeResource s_b = new NativeResource(duplicate(), release);"
                     "NativeResource s_c = new NativeResource(duplicate(), release);")
            exe = multi("void main() { unsafe {" + setup + call + "} }")
            status, text, events = run(exe)
            if status != 1 or "native transfer aliases another resource" not in text or events != "OV":
                raise RuntimeError(f"multiple aliases: {status} {events}\n{text}")
        for call in ("pair_status(transfer s_a, transfer s_a, transfer s_c, 0);",
                     "pair_borrow(s_a, transfer s_b, transfer s_a);",
                     "pair_borrow(s_a, transfer s_a, transfer s_c);"):
            emit(DECL + "void main() { unsafe {" + owners + call + "} }",
                 "transfer owner cannot also be passed")

        for body, error in (
            (OWNER + "queue_take(s_item);", "requires explicit transfer"),
            (OWNER + "queue_false(s_item);", "requires explicit transfer"),
            (OWNER + "queue_always(s_item);", "requires explicit transfer"),
            (OWNER + "consume(s_item);", "requires explicit transfer"),
            (OWNER + "status_c_int_zero(s_item);", "requires explicit transfer"),
            (OWNER + "status_c_int_nonzero(s_item);", "requires explicit transfer"),
            (OWNER + "inspect(transfer s_item);", "only supported for a native transfer parameter"),
            ("NativePtr v_p; queue_take(transfer v_p);", "strong NativeResource"),
            ("Item v_item = Item('A', 0, Leaf('A')); queue_take(transfer v_item);", "strong NativeResource"),
            ("queue_take(transfer null);", "strong NativeResource"),
            ("NativeResource s_item = new NativeResource(null, release_other); queue_take(transfer s_item);", "pointee type and constness"),
            ("NativeResource s_item = new NativeResource(acquire_const(1), release_const); queue_take(transfer s_item);", "pointee type and constness"),
            (OWNER + "const_take(transfer s_item);", "pointee type and constness"),
            (OWNER + "transfer s_item;", "only supported for a native transfer parameter"),
            (OWNER + "bool v_bad = transfer s_item;", "only supported for a native transfer parameter"),
            ("List<int64> s_values = new List<int64>(); queue_take(transfer s_values);", "strong NativeResource"),
            (OWNER + "queue_take(v_p = transfer s_item);", "does not accept named arguments"),
            (OWNER + "inspect(v_p = transfer s_item);", "does not accept named arguments"),
            (OWNER + "late(transfer s_item, inspect(s_item) == 0);", None),
            (OWNER + 'mixed("hello", transfer s_item, v_ch, s_item, s_values, 0);',
             "transfer owner cannot also be passed"),
        ):
            emit(DECL + "void main() { unsafe {" + body.replace("MODE", "0") + "} }", error)
        helpers = '''
bool ordinary(int64 v_item) { return true; }
bool ordinary_named({required int64 v_item}) { return true; }
bool generic<T : unmanaged>(T v_item) { return true; }
bool generic_named<T : unmanaged>({required T v_item}) { return true; }
'''
        for operation, error in (
            ("ordinary(transfer s_item);", "only supported for a native transfer parameter"),
            ("ordinary_named(v_item = transfer s_item);", "only supported for a native transfer parameter"),
            ("print(transfer s_item);", "only supported for a native transfer parameter"),
            ("generic<int64>(transfer s_item);", "only supported for a native transfer parameter"),
            ("generic_named<int64>(v_item = transfer s_item);", "only supported for a native transfer parameter"),
        ):
            emit(DECL + helpers + "void main() { unsafe {" +
                 OWNER.replace("MODE", "0") + operation + "} }", error)
        emit(DECL + "void main() { NativeResource s_item = new NativeResource(null, release); "
             "queue_take(transfer s_item); }", "requires an unsafe block")
        for call in ("queue_false(transfer s_item);", "queue_always(transfer s_item);",
                     "consume(transfer s_item);", "take_null(transfer s_item);",
                     "take_nonnull(transfer s_item);", "status_c_int_zero(transfer s_item);",
                     "status_c_int_nonzero(transfer s_item);"):
            emit(DECL + "void main() { NativeResource s_item = new NativeResource(null, release); " +
                 call + " }", "requires an unsafe block")
        for declaration, error in (
            ('extern "C" bool bad(c_take_if_eq(42) Item v_p);', "require an integer result"),
            ('extern "C" c_borrow c_int bad(c_take_if_ne(-1) Item v_p);', "require an integer result"),
            ('extern "C" c_int bad(c_take_if_eq(1.5) Item v_p);', "requires an integer literal"),
            ('extern "C" c_int bad(c_take_if_eq(foo) Item v_p);', "requires an integer literal"),
            ('extern "C" c_int bad(c_take_if_eq(18446744073709551616) Item v_p);', "literal is out of range"),
            ('extern "C" c_int bad(c_take_if_eq(-9223372036854775809) Item v_p);', "literal is out of range"),
            ('extern "C" c_int bad(c_take_if_true Item v_p);', "bool (_Bool) result"),
            ('extern "C" void bad(c_take_if_false Item v_p);', "bool (_Bool) result"),
            ('extern "C" c_int bad(c_take_if_false Item v_p);', "bool (_Bool) result"),
            ('extern "C" void bad(c_take_if_null Item v_p);', "require a C pointer result"),
            ('extern "C" c_int bad(c_take_if_nonnull Item v_p);', "require a C pointer result"),
            ('extern "C" bool bad(c_take_if_null Item v_p);', "require a C pointer result"),
            ('extern "C" Item bad(c_take_if_nonnull Item v_p);', "require a C pointer result"),
            ('extern "C" NativePtr bad(c_take_if_false Item v_p);', "bool (_Bool) result"),
            ('extern "C" bool bad(c_take_if_zero Item v_p);', "require an integer result"),
            ('extern "C" void bad(c_take_if_nonzero Item v_p);', "require an integer result"),
            ('extern "C" float64 bad(c_take_if_zero Item v_p);', "require an integer result"),
            ('extern "C" char4 bad(c_take_if_nonzero Item v_p);', "require an integer result"),
            ('extern "C" NativePtr bad(c_take_if_zero Item v_p);', "require an integer result"),
            ('extern "C" c_borrow c_int bad(c_take_if_zero Item v_p);', "require an integer result"),
            ('extern "C" c_owned Item bad(c_take_if_zero Item v_p);', "require an integer result"),
            ('extern "C" c_owned bool bad(c_take_if_true Item v_p);', "bool (_Bool) result"),
            ('extern "C" c_owned c_int bad(c_take_if_nonzero Item v_p);', "require an integer result"),
            ('extern "C" bool bad(c_take_if_true Item? v_p);', "cannot be nullable or an array"),
            ('extern "C" bool bad(c_take_if_true Item[] v_p);', "cannot be nullable or an array"),
            ('extern "C" bool bad(c_take_if_false Item? v_p);', "cannot be nullable or an array"),
            ('extern "C" void bad(c_take_always Item[] v_p);', "cannot be nullable or an array"),
            ('extern "C" bool bad(c_take_if_true NativePtr v_p);', "supported scalar type"),
            ('struct Managed { string v_text; } extern "C" bool bad(c_take_if_true Managed v_p);', "requires a C struct type"),
        ):
            emit(DECL + declaration + "void main() {}", error)

        for result_type, name, literal in (
            ("int8", "literal_invalid", "128"),
            ("int8", "literal_invalid", "-129"),
            ("uint8", "literal_invalid_unsigned", "-1"),
            ("uint8", "literal_invalid_unsigned", "256"),
        ):
            emit(f'extern "C" {result_type} {name}(c_take_if_eq({literal}) int8 v_p);'
                 "void main() {}", "C header signature validation failed")

        abi_program = DECL + "void main() { unsafe {" + OWNER.replace("MODE", "1") + "queue_take(transfer s_item); } }"
        for wrong in ("int queue_take(struct Item *);",
                      "_Bool queue_take(const struct Item *);",
                      "_Bool queue_take(struct Other *);",
                      "_Bool queue_take(void *);"):
            header.write_text(HEADER.replace("_Bool queue_take(struct Item *);", wrong))
            emit(abi_program, "C header signature validation failed")
        header.write_text(HEADER)
        for wrong in ("long status_c_int_zero(struct Item *);",
                      "int status_c_int_zero(const struct Item *);"):
            header.write_text(HEADER.replace("int status_c_int_zero(struct Item *);", wrong))
            emit(DECL + "void main() { unsafe {" + OWNER.replace("MODE", "0") +
                 "status_c_int_zero(transfer s_item); } }", "C header signature validation failed")
        header.write_text(HEADER)
        for original, wrong, call in (
            ("void *take_null(struct Item *);", "const void *take_null(struct Item *);", "take_null"),
            ("void *take_null(struct Item *);", "void *take_null(const struct Item *);", "take_null"),
            ("const struct Item *typed_nonnull(const struct Item *);",
             "struct Item *typed_nonnull(const struct Item *);", "typed_nonnull"),
            ("const int *borrowed_null(struct Item *);", "int *borrowed_null(struct Item *);", "borrowed_null"),
        ):
            header.write_text(HEADER.replace(original, wrong))
            owner = ("NativeResource s_item = new NativeResource(acquire_const(0), release_const);"
                     if call == "typed_nonnull" else OWNER.replace("MODE", "0"))
            emit(DECL + "void main() { unsafe {" + owner + f"{call}(transfer s_item); }} }}",
                 "C header signature validation failed")
        header.write_text(HEADER)
        header.write_text(HEADER.replace(
            "_Bool mixed(const char *, struct Item *, uint32_t *, const struct Item *, int *, int);",
            "_Bool mixed(const char *, const struct Item *, uint32_t *, const struct Item *, int *, int);"))
        emit(DECL + "void main() { unsafe {" + mixed_setup.replace("MODE", "0") +
             'mixed("hello", transfer s_item, v_ch, s_other, s_values, 0); } }',
             "C header signature validation failed")
        header.write_text(HEADER)
        for name, replacement in (
            ("queue_false", "int queue_false(struct Item *);"),
            ("queue_false", "_Bool queue_false(const struct Item *);"),
            ("queue_always", "void queue_always(struct Item *);"),
            ("consume", "_Bool consume(struct Item *);"),
        ):
            declarations = {"queue_false": "queue_false(transfer s_item);",
                            "queue_always": "queue_always(transfer s_item);",
                            "consume": "consume(transfer s_item);"}[name]
            program = DECL + "void main() { unsafe {" + OWNER.replace("MODE", "0") + declarations + "} }"
            original = re.search(rf"[^;\n]+{name}\([^;]+\);", HEADER).group(0)
            header.write_text(HEADER.replace(original, replacement))
            emit(program, "C header signature validation failed")
            header.write_text(HEADER)
        check_module_signatures(compiler, root, cbuild, checked)
        check_library(compiler, root, cbuild, checked)
        from native_transfer_outputs_tests import check as check_transfer_outputs
        check_transfer_outputs(compiler, cc, args.asan)
        print("PASS native transfer: scalar/nested struct/opaque, exact ABI/const/module contracts, explicit/unsafe/call contexts, true free/retain, false, closed, exceptions/fatal, application/library allocation sweeps")


def check_asan(root, emit, cbuild, run, provider):
    # Verify the tool actually detects a freed read before trusting the probe.
    self_test = root / "asan-self-test.c"
    self_test.write_text('''#include <stdlib.h>
int main(void) {
    volatile int *p = malloc(sizeof(*p));
    if (!p) return 2;
    *p = 7; free((void *)p); return *p;
}
''', encoding="utf-8")
    flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-g", "-O0"]
    executable = root / "asan-self-test"
    cbuild(executable, [self_test], flags=flags)
    status, text = run_command([executable], root)
    if status == 0 or "AddressSanitizer: heap-use-after-free" not in text:
        raise RuntimeError(f"ASan failed to detect intentional use-after-free: {status}\n{text}")
    for mode in (1, 8):
        emit(DECL + "void main() { unsafe {" + OWNER.replace("MODE", str(mode)) +
             "print(queue_take(transfer s_item)); print(s_item.isOpen()); } }")
        executable = root / "asan-transfer"
        # Compile both generated code and the freeing provider with ASan.
        cbuild(executable, [FIXTURES / "allocation_probe.c", provider], [root],
               flags + ["-DVO4_RUNTIME_VALIDATE"])
        status, text, events = run(executable)
        if status != 0 or text != "true\nfalse" or events != "OTC":
            raise RuntimeError(f"ASan transfer mode {mode}: {status} {events}\n{text}")
    for name in ("take_null", "take_nonnull", "borrowed_null"):
        emit(DECL + "void main() { unsafe {" + OWNER.replace("MODE", "0") +
             f"{name}(transfer s_item); print(s_item.isOpen()); }} }}")
        executable = root / "asan-pointer-transfer"
        cbuild(executable, [FIXTURES / "allocation_probe.c", provider], [root],
               flags + ["-DVO4_RUNTIME_VALIDATE"])
        status, text, events = run(executable)
        expected = "OPC" if name == "take_nonnull" else "ONC"
        if status != 0 or text != "false" or events != expected:
            raise RuntimeError(f"ASan pointer transfer {name}: {status} {events}\n{text}")
    for policy, mode in (("zero", 0), ("nonzero", 1)):
        emit(DECL + "void main() { unsafe {" + OWNER.replace("MODE", str(mode)) +
             f"status_c_int_{policy}(transfer s_item); print(s_item.isOpen()); }} }}")
        executable = root / "asan-integer-transfer"
        cbuild(executable, [FIXTURES / "allocation_probe.c", provider], [root],
               flags + ["-DVO4_RUNTIME_VALIDATE"])
        status, text, events = run(executable)
        if status != 0 or text != "false" or events != "OSC":
            raise RuntimeError(f"ASan integer transfer {policy}: {status} {events}\n{text}")
    emit(DECL + '''void main() { unsafe {
        NativeResource s_item = new NativeResource(acquire(1), release);
        NativeResource s_other = new NativeResource(acquire(0), release);
        char4 v_ch = 'A'; List<int64> s_values = new List<int64>(); s_values.add(4);
        print(mixed("hello", transfer s_item, v_ch, s_other, s_values, 0));
    } }''')
    executable = root / "asan-mixed"
    cbuild(executable, [FIXTURES / "allocation_probe.c", provider], [root],
           flags + ["-DVO4_RUNTIME_VALIDATE"])
    status, text, events = run(executable)
    if status != 0 or text != "true" or events != "OOMCV":
        raise RuntimeError(f"ASan mixed transfer: {status} {events}\n{text}")
    print("PASS ASan immediate free: direct and nested struct")


def check_module_signatures(compiler, root, cbuild, checked):
    app, a, b = (root / name / "main.vo4" for name in ("app", "a", "b"))
    for path in (app, a, b):
        path.parent.mkdir()
    app.write_text("module app; import a; import b; void main() {}", encoding="utf-8")
    output = root / "modules.c"
    # These have the same C ABI. The ownership contract must nevertheless be
    # identical in every module, independent of which declaration is seen first.
    policies = (
        'extern "C" bool native(c_take_if_true char4 v_p);',
        'extern "C" bool native(c_take_if_false char4 v_p);',
        'extern "C" bool native(c_take_always char4 v_p);',
        'extern "C" bool native(c_inout char4 v_p);',
        'extern "C" bool native(c_in char4 v_p);',
    )
    for i, transfer in enumerate(policies):
        for ordinary in policies[i + 1:]:
            for first, second in ((transfer, ordinary), (ordinary, transfer)):
                a.write_text("module a; " + first, encoding="utf-8")
                b.write_text("module b; " + second, encoding="utf-8")
                output.write_text("preserve", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", app, output], root)
                if status == 0 or "conflicting external declarations for 'native'" not in text:
                    raise RuntimeError(f"cross-module transfer contract mismatch accepted: {status}\n{text}")
                if output.read_text(encoding="utf-8") != "preserve":
                    raise RuntimeError("cross-module rejection modified the output")
    pointer_policies = (
        'extern "C" NativePtr native(c_take_if_null char4 v_p);',
        'extern "C" NativePtr native(c_take_if_nonnull char4 v_p);',
        'extern "C" NativePtr native(c_inout char4 v_p);',
    )
    for i, first in enumerate(pointer_policies):
        for second in pointer_policies[i + 1:]:
            for left, right in ((first, second), (second, first)):
                a.write_text("module a; " + left, encoding="utf-8")
                b.write_text("module b; " + right, encoding="utf-8")
                output.write_text("preserve", encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", app, output], root)
                if status == 0 or "conflicting external declarations for 'native'" not in text:
                    raise RuntimeError(f"cross-module pointer policy mismatch: {status}\n{text}")
                if output.read_text(encoding="utf-8") != "preserve":
                    raise RuntimeError("cross-module rejection modified the output")
    integer_policies = (
        'extern "C" c_int native(c_take_if_zero char4 v_p);',
        'extern "C" c_int native(c_take_if_nonzero char4 v_p);',
        'extern "C" c_int native(c_take_if_eq(42) char4 v_p);',
        'extern "C" c_int native(c_take_if_eq(43) char4 v_p);',
        'extern "C" c_int native(c_take_if_ne(42) char4 v_p);',
        'extern "C" c_int native(c_take_if_eq(-1) char4 v_p);',
        'extern "C" c_int native(c_inout char4 v_p);',
    )
    for i, first in enumerate(integer_policies):
        for second in integer_policies[i + 1:]:
            for left, right in ((first, second), (second, first)):
                a.write_text("module a; " + left, encoding="utf-8")
                b.write_text("module b; " + right, encoding="utf-8")
                status, text = run_command([compiler, "--emit-c", app, output], root)
                if status == 0 or "conflicting external declarations for 'native'" not in text:
                    raise RuntimeError(f"cross-module integer policy mismatch: {status}\n{text}")
    transfer = policies[0]
    a.write_text("module a; " + transfer, encoding="utf-8")
    b.write_text("module b; " + transfer, encoding="utf-8")
    header = root / "module-api.h"
    header.write_text("#include <stdint.h>\n_Bool native(uint32_t *);\n", encoding="utf-8")
    provider = root / "module-api.c"
    provider.write_text('#include "module-api.h"\n_Bool native(uint32_t *p) { (void)p; return 1; }\n',
                        encoding="utf-8")
    checked([compiler, "--emit-c", "--c-header", header, app, output])
    executable = root / "modules.exe"
    cbuild(executable, [output, provider], [root])
    checked([executable])


def check_library(compiler, root, cbuild, checked):
    sys.path.insert(0, str(ROOT / "scripts"))
    from compiler_sources import sources
    generator = root / "generate.exe"
    units = [ROOT / "compiler" / "src" / "compiler.c"]
    units += [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
    cbuild(generator, [FIXTURES / "native_transfer_generate.c", *units],
           [ROOT / "compiler" / p for p in ("include", "src", "runtime")])
    checked([generator])
    probe = root / "library-probe.exe"
    cbuild(probe, [FIXTURES / "native_transfer_library_probe.c"], [root])
    checked([probe])
    feature = root / "transfer-wide-feature.exe"
    supported, _ = run_command([feature], root)
    if supported == 0:
        pilot = root / "pilot.c"
        code = pilot.read_text(encoding="utf-8")
        signature = "static int64_t vo_native_int_result(int value)"
        guard = "if (sizeof(int) > sizeof(int64_t) || INT_MIN < INT64_MIN || INT_MAX > INT64_MAX)"
        helper = re.search(re.escape(signature) + r" \{\n.*?\n\}", code, re.DOTALL)
        if not helper or helper.group().count(guard) != 1:
            raise RuntimeError("could not model library wide result helper")
        changed = helper.group().replace(signature, "static int64_t vo_native_int_result(__int128 value)", 1)
        changed = changed.replace(guard, "if (value > INT64_MAX || value < INT64_MIN)", 1)
        code = code.replace(helper.group(), changed, 1)
        for policy in ("zero", "nonzero"):
            pattern = rf"int (vo_native_take_result_\d+) = (status_{policy}\([^\n;]+\));"
            code, count = re.subn(pattern,
                r"__int128 \1 = (\2, ((__int128)INT64_MAX + 1));", code)
            if count != 1:
                raise RuntimeError("could not model library wide transfer")
        pilot.write_text(code, encoding="utf-8")
        cbuild(probe, [FIXTURES / "native_transfer_library_probe.c"], [root],
               ["-DSIMULATED_WIDE_TRANSFER"])
        checked([probe])


if __name__ == "__main__":
    main()
