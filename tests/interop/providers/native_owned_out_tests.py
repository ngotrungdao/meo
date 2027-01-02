#!/usr/bin/env python3
"""Owned T** outputs: exact ABI, immediate registration, and failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import tempfile

from tests.interop.resources.native_resource_tests import (SCALARS, TYPED_DECL, TYPED_HEADER, TYPED_PROVIDER,
                                   STRUCT_DECL, STRUCT_HEADER, STRUCT_PROVIDER)
from tests.support.test_support import build_windows_coff_archive, build_windows_executable, run_command, sweep_native_owners

FIXTURES = TESTS
DECL = "import std.console { print }; " + TYPED_DECL + STRUCT_DECL + '''
extern "C" c_int out_record(c_owned_out Record p, c_int modeValue);
extern "C" c_int out_const(const c_owned_out Record p);
extern "C" c_int out_pair(c_owned_out Record aValue, c_owned_out Record bValue, c_inout Record oldValue, c_int modeValue);
extern "C" char4 out_bad_result(c_owned_out Record p);
extern "C" c_owned Record out_factory(c_owned_out Record p, c_int modeValue);
extern "C" c_owned Record out_factory_pair(c_owned_out Record aValue, c_owned_out Record bValue, c_inout Record oldValue);
extern "C" c_int out_late(c_owned_out Record p, c_int statusValue);
extern "C" c_int out_bad_borrow(c_owned_out Record p, c_inout Record oldValue);
extern "C" void close_wrong(c_inout c_int p);
extern "C" void borrowed_slot(c_inout c_ptr Record p);
extern "C" c_owned Record open_tracked();
extern "C" void close_tracked(c_inout Record p);
extern "C" c_int out_triple(c_owned_out Record aValue, c_owned_out Record bValue, c_owned_out Record cValue, c_inout Record oldValue, c_int modeValue);
extern "C" c_owned Record out_triple_factory(c_owned_out Record aValue, c_owned_out Record bValue, c_owned_out Record cValue, c_inout Record oldValue, c_int modeValue);
'''
HEADER = TYPED_HEADER + STRUCT_HEADER + '''
int out_record(struct Record **, int); int out_const(const struct Record **);
int out_pair(struct Record **, struct Record **, struct Record *, int);
uint32_t out_bad_result(struct Record **);
struct Record *out_factory(struct Record **, int);
struct Record *out_factory_pair(struct Record **, struct Record **, struct Record *);
int out_late(struct Record **, int);
int out_bad_borrow(struct Record **, struct Record *);
void close_wrong(int *);
void borrowed_slot(struct Record **);
struct Record *open_tracked(void); void close_tracked(struct Record *);
int out_triple(struct Record **, struct Record **, struct Record **, struct Record *, int);
struct Record *out_triple_factory(struct Record **, struct Record **, struct Record **, struct Record *, int);
'''
PROVIDER = TYPED_PROVIDER + STRUCT_PROVIDER + '''
int out_record(struct Record **p, int mode) {
    if (!p || *p) abort();
    *p = mode && mode != 4 ? open_record(mode == 3 ? 2 : 1) : NULL;
    return mode == 2 || mode == 4 ? -7 : 0;
}
int out_const(const struct Record **p) {
    if (!p || *p) abort(); *p = open_record(1); return -8;
}
int out_pair(struct Record **a, struct Record **b, struct Record *old, int mode) {
    if (!a || !b || a == b || *a || *b) abort();
    *a = mode == 1 ? old : open_record(1);
    *b = mode == 2 ? *a : open_record(1);
    return -9;
}
uint32_t out_bad_result(struct Record **p) { out_record(p, 1); return 0xd800; }
struct Record *out_factory(struct Record **p, int mode) {
    out_record(p, 1); return mode ? *p : open_record(1);
}
struct Record *out_factory_pair(struct Record **a, struct Record **b, struct Record *old) {
    out_pair(a, b, old, 2); return open_record(1);
}
int out_late(struct Record **p, int status) { out_record(p, 1); return status; }
int out_bad_borrow(struct Record **p, struct Record *old) {
    out_record(p, 1); old->leaf.ch = 0xd800; return 0;
}
void close_wrong(int *p) { native_close(p); }
/* Identity ledger: every real malloc and free by address, in order. */
static void ledger(int event, const void *p) {
    FILE *file = fopen("ledger", "ab");
    if (!file || fprintf(file, "%c %p\\n", event, p) < 0 || fclose(file)) abort();
}
struct Record *open_tracked(void) { struct Record *p = open_record(1); ledger('O', p); return p; }
void close_tracked(struct Record *p) { ledger('C', p); native_close(p); }
/* 0: [p, old, q]  1: [p, p, q]  2: [q, p, p]  3: [p, q, r] */
static void out_three(struct Record **a, struct Record **b, struct Record **c, struct Record *old, int mode) {
    if (!a || !b || !c || a == b || b == c || a == c || *a || *b || *c || !old) abort();
    *a = open_tracked();
    *b = mode == 0 ? old : mode == 1 ? *a : open_tracked();
    *c = mode == 2 ? *b : open_tracked();
}
int out_triple(struct Record **a, struct Record **b, struct Record **c, struct Record *old, int mode) {
    out_three(a, b, c, old, mode); return -9;
}
/* 0: [p, p, q] -> r  1: [p, q, r] -> q  2: [p, q, r] -> old  3: [p, p, q] -> p  4: [p, q, r] -> s */
struct Record *out_triple_factory(struct Record **a, struct Record **b, struct Record **c, struct Record *old, int mode) {
    out_three(a, b, c, old, mode == 0 || mode == 3 ? 1 : 3);
    return mode == 1 ? *b : mode == 2 ? old : mode == 3 ? *a : open_tracked();
}
'''
for vo, c in SCALARS:
    DECL += f'extern "C" c_int out_{vo}(c_owned_out {vo} p);\n'
    HEADER += f'int out_{vo}({c} **);\n'
    PROVIDER += f'int out_{vo}({c} **p) {{ if (!p || *p) abort(); *p = open_{vo}(1); return -1; }}\n'
for vo, c in (("c_char", "char"), ("c_int", "int")):
    DECL += (f'extern "C" c_int out_const_{vo}(const c_owned_out {vo} p); '
             f'extern "C" void close_out_const_{vo}(c_in {vo} p);\n')
    HEADER += f'int out_const_{vo}(const {c} **); void close_out_const_{vo}(const {c} *);\n'
    PROVIDER += (f'int out_const_{vo}(const {c} **p) {{ if (!p || *p) abort(); *p = open_{vo}(1); return -2; }} '
                 f'void close_out_const_{vo}(const {c} *p) {{ native_close((void *)p); }}\n')

DECL += '''
extern "C" bool out_cond_bool(c_owned_out_if_true Record yes, c_owned_out_if_false Record noValue, bool resultValue);
extern "C" bool out_cond_const(const c_owned_out_if_true Record outValue);
extern "C" c_int out_cond_int(c_owned_out_if_zero Record zeroValue, c_owned_out_if_nonzero Record nonzeroValue, c_owned_out_if_eq(-7) Record eq, c_owned_out_if_ne(-7) Record neValue, c_int resultValue);
extern "C" NativePtr out_cond_pointer(c_owned_out_if_null Record nullValue, c_owned_out_if_nonnull Record nonnullValue, c_int resultValue);
extern "C" c_int out_cond_freed(c_owned_out_if_nonzero Record outValue);
extern "C" c_int out_cond_invalid(c_owned_out_if_nonzero Record outValue);
extern "C" c_int out_cond_bad_borrow(c_owned_out_if_nonzero Record outValue, c_inout char4 chValue);
extern "C" c_owned Record out_cond_factory(c_owned_out_if_nonnull Record outValue, c_int modeValue);
extern "C" c_owned Record out_cond_transfer_factory(c_take_if_nonnull Record firstValue, c_take_if_nonnull Record secondValue, c_owned_out_if_nonnull Record aValue, c_owned_out_if_nonnull Record bValue, c_int modeValue);
extern "C" void out_void(c_owned_out Record outValue);
'''
HEADER += '''
_Bool out_cond_bool(struct Record **, struct Record **, _Bool);
_Bool out_cond_const(const struct Record **);
int out_cond_int(struct Record **, struct Record **, struct Record **, struct Record **, int);
void *out_cond_pointer(struct Record **, struct Record **, int);
int out_cond_freed(struct Record **);
int out_cond_invalid(struct Record **);
int out_cond_bad_borrow(struct Record **, uint32_t *);
struct Record *out_cond_factory(struct Record **, int);
struct Record *out_cond_transfer_factory(struct Record *, struct Record *, struct Record **, struct Record **, int);
void out_void(struct Record **);
'''
PROVIDER += '''
static struct Record *out_cond_value(int eligible) {
    return eligible ? open_record(1) : (struct Record *)(uintptr_t)1;
}
_Bool out_cond_bool(struct Record **yes, struct Record **no, _Bool result) {
    *yes = out_cond_value(result != 0);
    *no = out_cond_value(result == 0);
    return result;
}
_Bool out_cond_const(const struct Record **out) {
    *out = open_record(1);
    return 1;
}
int out_cond_int(struct Record **zero, struct Record **nonzero, struct Record **eq,
                 struct Record **ne, int result) {
    *zero = out_cond_value(result == 0);
    *nonzero = out_cond_value(result != 0);
    *eq = out_cond_value(result == -7);
    *ne = out_cond_value(result != -7);
    return result;
}
void *out_cond_pointer(struct Record **null_out, struct Record **nonnull_out, int result) {
    *null_out = out_cond_value(result == 0);
    *nonnull_out = out_cond_value(result != 0);
    return result == 0 ? NULL : (void *)(uintptr_t)1;
}
int out_cond_freed(struct Record **out) {
    struct Record *released = open_record(1);
    *out = released;
    native_close(released);
    return 0;
}
int out_cond_invalid(struct Record **out) {
    *out = open_record(1);
    (*out)->leaf.ch = 0xd800;
    return 1;
}
int out_cond_bad_borrow(struct Record **out, uint32_t *ch) {
    *out = open_record(1);
    *ch = 0xd800;
    return 1;
}
struct Record *out_cond_factory(struct Record **out, int mode) {
    if (!mode) {
        *out = (struct Record *)(uintptr_t)1;
        return NULL;
    }
    if (mode == 2) {
        *out = open_record(1);
        return *out;
    }
    *out = open_record(1);
    return open_record(1);
}
struct Record *out_cond_transfer_factory(struct Record *first, struct Record *second,
        struct Record **a, struct Record **b, int mode) {
    if (!mode) {
        *a = (struct Record *)(uintptr_t)1;
        *b = (struct Record *)(uintptr_t)1;
        return NULL;
    }
    native_close(first);
    native_close(second);
    *a = open_record(1);
    *b = open_record(1);
    return open_record(1);
}
void out_void(struct Record **out) { *out = open_record(1); }
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "interop/resources/native_resource_cases.json").read_text())
    with tempfile.TemporaryDirectory(prefix="native-owned-out-") as directory:
        root = Path(directory)
        source, output = root / "program.meo", root / "program.c"
        header, provider, archive = root / "api.h", root / "api.c", root / "api.a"
        header.write_text(data["header"] + HEADER, encoding="utf-8")
        provider.write_text(data["provider"] + STRUCT_HEADER + PROVIDER, encoding="utf-8")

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

        def build(body):
            source.write_text(DECL + body, encoding="utf-8")
            checked([compiler, "--emit-c", "--c-header", header, source, output])
            code = output.read_text(encoding="utf-8")
            if re.search(r"\bout_\w+\([^\n]*\(void\s*\*\s*\*\)", code):
                raise RuntimeError("owned slot used a void** cast")
            exe = root / "probe.exe"
            if os.name == "nt":
                build_windows_executable(compiler, exe, [FIXTURES / "memory/allocations/providers/allocation_probe.c", archive],
                                         root, include_dirs=[root], extra_flags=["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS"])
            else:
                checked([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-I", root, "-o", exe,
                         FIXTURES / "memory/allocations/providers/allocation_probe.c", archive, "-lm", "-pthread"])
            return exe

        def run(exe, failure=None):
            status, text = run_command([exe] + ([] if failure is None else [failure]), root)
            marker = root / "calls"
            events = marker.read_text() if marker.exists() else ""
            if marker.exists():
                marker.unlink()
            if events.count("O") != events.count("C"):
                raise RuntimeError(f"owned-output leak/double release: {events}\n{text}")
            return status, text, events

        program = '''
exception Problem { int64 codeValue; }
int64 fail_arg() { throw Problem(7); }
void throwing() { unsafe {
    own NativeResource pOwner = new NativeResource(null, close_record);
    out_record(pOwner, 2); throw Problem(8);
} }
void main() { unsafe {
    own NativeResource pOwner = new NativeResource(null, close_record);
    print(pOwner.isOpen()); print(out_record(pOwner, 0)); print(pOwner.isOpen());
    print(out_record(pOwner, 4)); print(pOwner.isOpen());
    print(out_record(pOwner, 2)); print(pOwner.isOpen());
    pOwner.close(); pOwner.close();
    print(out_record(pOwner, 1)); pOwner.close();
    try { out_late(pOwner, fail_arg()); } catch (Problem e) { print(e.codeValue); }
    own NativeResource constOwner = new NativeResource(null, close_const_record);
    print(out_const(constOwner)); print(read_record(constOwner));
    own NativeResource old = new NativeResource(open_record(1), close_record);
    own NativeResource aOwner = new NativeResource(null, close_record);
    own NativeResource bOwner = new NativeResource(null, close_record);
    print(out_pair(aOwner, bOwner, old, 0));
    aOwner.close(); bOwner.close();
    own NativeResource factory = new NativeResource(out_factory(aOwner, 0), close_record);
    own NativeResource cond_yes = new NativeResource(null, close_record);
    own NativeResource cond_no = new NativeResource(null, close_record);
    out_cond_bool(cond_yes, cond_no, true);
    own NativeResource cond_out = new NativeResource(null, close_record);
    own NativeResource cond_factory = new NativeResource(out_cond_factory(cond_out, 1), close_record);
} try { throwing(); } catch (Problem laterValue) { print(laterValue.codeValue); }
''' + "".join(
    f'unsafe {{ own NativeResource owner{vo} = new NativeResource(null, close_{vo}); print(out_{vo}(owner{vo})); }}\n'
    for vo, _ in SCALARS) + "".join(
    f'unsafe {{ NativeResource const_{vo} = new NativeResource(null, close_out_const_{vo}); print(out_const_{vo}(const_{vo})); }}\n'
    for vo in ("c_char", "c_int")) + "}"
        exe = build(program)
        expected = ("false\n0\nfalse\n-7\nfalse\n-7\ntrue\n0\n7\n-8\n65\n-9\n8"
                    + "\n-1" * len(SCALARS) + "\n-2\n-2")
        sweep_native_owners(run, exe, expected)

        for operation, error, opened in (
            ("out_record(aOwner, 1); out_record(aOwner, 1);", "already open", 2),
            ("out_late(aOwner, out_record(aOwner, 1));", "already open", 2),
            ("out_record(aOwner, 3);", "invalid Unicode scalar", 2),
            ("out_bad_result(aOwner);", "invalid Unicode scalar", 2),
            ("out_bad_borrow(aOwner, old);", "invalid Unicode scalar", 2),
            ("out_pair(aOwner, bOwner, old, 1);", "aliases an owned handle", 2),
            ("out_pair(aOwner, bOwner, old, 2);", "aliases an owned handle", 2),
            ("own NativeResource fOwner = new NativeResource(out_factory(aOwner, 1), close_record);",
             "factory result aliases", 2),
            ("own NativeResource fOwner = new NativeResource(out_factory_pair(aOwner, bOwner, old), close_record);",
             "aliases an owned handle", 3),
        ):
            exe = build('''void main() { unsafe {
                own NativeResource old = new NativeResource(open_record(1), close_record);
                own NativeResource aOwner = new NativeResource(null, close_record);
                own NativeResource bOwner = new NativeResource(null, close_record);
            ''' + operation + "} }")
            status, text, events = run(exe)
            if status != 1 or error not in text or events.count("O") != opened:
                raise RuntimeError(f"owned-output fatal {operation}: {events}\n{text}")

        # Same-call alias shapes with a per-address ledger of real provider
        # malloc/free: every distinct allocation, including the borrowed
        # owner, is released exactly once, and every distinct output is
        # attached even when a later or earlier output aliases.
        def ledger_check(label, opened):
            path = root / "ledger"
            events = path.read_text().split("\n") if path.exists() else []
            if path.exists():
                path.unlink()
            live, count = set(), 0
            for line in filter(None, (x.strip() for x in events)):
                event, address = line.split()
                if event == "O":
                    if address in live:
                        raise RuntimeError(f"{label}: address reacquired while live: {events}")
                    live.add(address); count += 1
                elif event != "C" or address not in live:
                    raise RuntimeError(f"{label}: duplicate or foreign release: {events}")
                else:
                    live.remove(address)
            if live or count != opened:
                raise RuntimeError(f"{label}: expected {opened} acquisitions each released once: {events}")

        for operation, error, opened in (
            ("print(out_triple(aOwner, bOwner, cOwner, old, 0));", "aliases an owned handle", 3),
            ("print(out_triple(aOwner, bOwner, cOwner, old, 1));", "aliases an owned handle", 3),
            ("print(out_triple(aOwner, bOwner, cOwner, old, 2));", "aliases an owned handle", 3),
            ("print(out_triple(aOwner, bOwner, cOwner, old, 3));", None, 4),
            ("own NativeResource rOwner = new NativeResource(out_triple_factory(aOwner, bOwner, cOwner, old, 0), close_tracked);",
             "aliases an owned handle", 4),
            ("own NativeResource rOwner = new NativeResource(out_triple_factory(aOwner, bOwner, cOwner, old, 1), close_tracked);",
             "factory result aliases", 4),
            ("own NativeResource rOwner = new NativeResource(out_triple_factory(aOwner, bOwner, cOwner, old, 2), close_tracked);",
             "factory result aliases", 4),
            ("own NativeResource rOwner = new NativeResource(out_triple_factory(aOwner, bOwner, cOwner, old, 3), close_tracked);",
             "factory result aliases", 3),
            ("own NativeResource rOwner = new NativeResource(out_triple_factory(aOwner, bOwner, cOwner, old, 4), close_tracked); print(rOwner.isOpen());",
             None, 5),
        ):
            exe = build('''void main() { unsafe {
                own NativeResource old = new NativeResource(open_tracked(), close_tracked);
                own NativeResource aOwner = new NativeResource(null, close_tracked);
                own NativeResource bOwner = new NativeResource(null, close_tracked);
                own NativeResource cOwner = new NativeResource(null, close_tracked);
            ''' + operation + " print(aOwner.isOpen()); print(bOwner.isOpen()); print(cOwner.isOpen()); print(99); } }")
            if (root / "ledger").exists():
                (root / "ledger").unlink()
            status, text, events = run(exe)
            if error is None:
                expected = ("-9\n" if "out_triple(" in operation else "true\n") + "true\ntrue\ntrue\n99"
                if status or text != expected:
                    raise RuntimeError(f"owned-output distinct {operation}: {status}\n{text}")
            elif status != 1 or error not in text or "99" in text or "true" in text:
                raise RuntimeError(f"owned-output alias fatal {operation}: {status}\n{text}")
            if events.count("O") != opened:
                raise RuntimeError(f"owned-output alias acquisitions {operation}: {events}")
            ledger_check(operation, opened)

        for body, error in (
            ("NativePtr p; out_record(p, 1);", "strong NativeResource"),
            ("own NativeResource pOwner = new NativeResource(null, close_record); out_pair(pOwner, pOwner, pOwner, 0);", "more than once"),
            ("own NativeResource aOwner = new NativeResource(null, close_record); own NativeResource bOwner = new NativeResource(null, close_record); out_pair(aOwner, bOwner, aOwner, 0);", "more than once"),
            ("own NativeResource pOwner = new NativeResource(null, close_const_record); out_record(pOwner, 1);", "constness"),
            ("own NativeResource pOwner = new NativeResource(null, close_record); out_const(pOwner);", "constness"),
            ("own NativeResource pOwner = new NativeResource(null, close_wrong); out_record(pOwner, 1);", "pointee type"),
            ("own NativeResource pOwner = new NativeResource(null, close_nullable);", "exact typed pointer"),
            ("own NativeResource pOwner = new NativeResource(null, close_record); close_record(pOwner);", "release function cannot borrow"),
            ("own NativeResource pOwner = new NativeResource(null, close_record); borrowed_slot(pOwner);", "NativePtr or NativeConstPtr local"),
        ):
            source.write_text(DECL + "void main() { unsafe {" + body + "} }", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"missing rejection {error}: {text}")
        source.write_text(DECL + '''void main() {
            own NativeResource pOwner = new NativeResource(null, close_record); out_record(pOwner, 1);
        }''', encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status == 0 or "requires an unsafe block" not in text:
            raise RuntimeError(f"unsafe ownership acquisition accepted: {text}")
        for parameter, error in (("c_owned_out c_int?", "cannot be nullable"),
                                 ("c_owned_out c_int[]", "cannot be an array"),
                                 ("c_owned_out NativePtr", "supported scalar type")):
            source.write_text(f'extern "C" c_int wrong({parameter} p); void main() {{}}',
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"invalid owned slot accepted: {parameter}\n{text}")
        # Header validation must reject either pointer level or pointee constness.
        source.write_text(DECL + '''void main() { unsafe {
            own NativeResource pOwner = new NativeResource(null, close_record); out_record(pOwner, 1);
        } }''', encoding="utf-8")
        original = header.read_text()
        for wrong in ("int out_record(const struct Record **, int);",
                      "int out_record(struct Record *const *, int);",
                      "int out_record(void **, int);"):
            header.write_text(original.replace("int out_record(struct Record **, int);", wrong))
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"owned output ABI mismatch accepted: {wrong}\n{text}")
        header.write_text(original)

        conditional = build('''void main() { unsafe {
            own NativeResource yesOwner = new NativeResource(null, close_record);
            own NativeResource no = new NativeResource(null, close_record);
            print(out_cond_bool(yesOwner, no, true));
            print(yesOwner.isOpen()); print(no.isOpen()); yesOwner.close();
            print(out_cond_bool(yesOwner, no, false));
            print(yesOwner.isOpen()); print(no.isOpen()); no.close();
            own NativeResource zero = new NativeResource(null, close_record);
            own NativeResource nonzero = new NativeResource(null, close_record);
            own NativeResource eqOwner = new NativeResource(null, close_record);
            own NativeResource ne = new NativeResource(null, close_record);
            print(out_cond_int(zero, nonzero, eqOwner, ne, 0));
            print(zero.isOpen()); print(nonzero.isOpen()); print(eqOwner.isOpen()); print(ne.isOpen());
            zero.close(); ne.close();
            print(out_cond_int(zero, nonzero, eqOwner, ne, -7));
            print(zero.isOpen()); print(nonzero.isOpen()); print(eqOwner.isOpen()); print(ne.isOpen());
            nonzero.close(); eqOwner.close();
            own NativeResource nullOwner = new NativeResource(null, close_record);
            own NativeResource nonnull = new NativeResource(null, close_record);
            NativePtr nullValue = out_cond_pointer(nullOwner, nonnull, 0);
            print(nullValue == null); print(nullOwner.isOpen()); print(nonnull.isOpen()); nullOwner.close();
            NativePtr nonnullValue = out_cond_pointer(nullOwner, nonnull, 1);
            print(nonnullValue != null); print(nullOwner.isOpen()); print(nonnull.isOpen()); nonnull.close();
            own NativeResource freed = new NativeResource(null, close_record);
            print(out_cond_freed(freed)); print(freed.isOpen());
            own NativeResource factory_out = new NativeResource(null, close_record);
            own NativeResource factory_null = new NativeResource(out_cond_factory(factory_out, 0), close_record);
            print(factory_null.isOpen()); print(factory_out.isOpen());
            own NativeResource factory_out2 = new NativeResource(null, close_record);
            own NativeResource factory = new NativeResource(out_cond_factory(factory_out2, 1), close_record);
            print(factory.isOpen()); print(factory_out2.isOpen());
            own NativeResource const_cond = new NativeResource(null, close_const_record);
            print(out_cond_const(const_cond)); print(const_cond.isOpen()); const_cond.close();
            own NativeResource fa = new NativeResource(open_record(1), close_record);
            own NativeResource fb = new NativeResource(open_record(1), close_record);
            own NativeResource oa = new NativeResource(null, close_record);
            own NativeResource ob = new NativeResource(null, close_record);
            own NativeResource fr0 = new NativeResource(
                out_cond_transfer_factory(transfer fa, transfer fb, oa, ob, 0), close_record);
            print(fa.isOpen()); print(fb.isOpen()); print(oa.isOpen()); print(ob.isOpen()); print(fr0.isOpen());
            own NativeResource fc = new NativeResource(open_record(1), close_record);
            own NativeResource fd = new NativeResource(open_record(1), close_record);
            own NativeResource oc = new NativeResource(null, close_record);
            own NativeResource od = new NativeResource(null, close_record);
            own NativeResource fr1 = new NativeResource(
                out_cond_transfer_factory(transfer fc, transfer fd, oc, od, 1), close_record);
            print(fc.isOpen()); print(fd.isOpen()); print(oc.isOpen()); print(od.isOpen()); print(fr1.isOpen());
            own NativeResource void_out = new NativeResource(null, close_record);
            out_void(void_out); print(void_out.isOpen()); void_out.close();
        } }''')
        status, text, _ = run(conditional)
        expected = ("true\ntrue\nfalse\nfalse\nfalse\ntrue\n"
                    "0\ntrue\nfalse\nfalse\ntrue\n"
                    "-7\nfalse\ntrue\ntrue\nfalse\n"
                    "true\ntrue\nfalse\ntrue\nfalse\ntrue\n"
                    "0\nfalse\nfalse\nfalse\ntrue\ntrue\ntrue\ntrue\n"
                    "true\ntrue\nfalse\nfalse\nfalse\nfalse\nfalse\ntrue\ntrue\ntrue\ntrue\n")
        if status or text != expected.rstrip("\n"):
            raise RuntimeError(f"conditional owned outputs failed: {status}\nactual={text!r}\nexpected={expected!r}")

        for operation, error, opened in (
            ("own NativeResource outOwner = new NativeResource(null, close_record); "
             "own NativeResource factory = new NativeResource(out_cond_factory(outOwner, 2), close_record);",
             "factory result aliases", 1),
            ("own NativeResource outOwner = new NativeResource(null, close_record); out_cond_invalid(outOwner);",
             "invalid Unicode scalar", 1),
            ("own NativeResource outOwner = new NativeResource(null, close_record); char4 chValue = 'A'; "
             "out_cond_bad_borrow(outOwner, chValue);",
             "invalid Unicode scalar", 1),
        ):
            exe = build("void main() { unsafe {" + operation + "} }")
            status, text, events = run(exe)
            if status != 1 or error not in text or events.count("O") != opened:
                raise RuntimeError(f"conditional owned-output fatal {operation}: {status}\n{events}\n{text}")

        # Predicate/result incompatibilities are diagnosed before codegen.
        for declaration, error in (
            ('extern "C" c_int wrong(c_owned_out_if_true c_int p);', "require a bool"),
            ('extern "C" bool wrong(c_owned_out_if_zero c_int p);', "require an integer result"),
            ('extern "C" c_int wrong(c_owned_out_if_null c_int p);', "require a C pointer result"),
            ('extern "C" void wrong(c_owned_out_if_nonzero c_int p);', "require an integer result"),
        ):
            source.write_text(declaration + " void main() {}", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"invalid conditional output predicate accepted: {declaration}\n{text}")

        # Target C range checks are emitted for output literals as for transfers.
        source.write_text(DECL + ' extern "C" c_signed_char bad(c_owned_out_if_eq(128) Record p); void main() {}',
                          encoding="utf-8")
        header.write_text(original + "\nsigned char bad(struct Record **);\n")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        header.write_text(original)
        if status == 0 or "meo_native_transfer_literal_out_of_range" not in text:
            raise RuntimeError(f"header validation accepted out-of-range owned-output literal: {text}")

        source.write_text(DECL + '''void main() { unsafe {
            own NativeResource aOwner = new NativeResource(null, close_record);
            own NativeResource bOwner = new NativeResource(null, close_record);
            out_cond_bool(aOwner, bOwner, true);
        } }''', encoding="utf-8")
        header.write_text(original.replace("_Bool out_cond_bool(", "int out_cond_bool("))
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        header.write_text(original)
        if status == 0 or "C header signature validation failed" not in text:
            raise RuntimeError(f"conditional output header mismatch accepted: {text}")
        print("PASS owned outputs: status, null/error ownership, scalar/const/struct ABI, aliases, exceptions, fatal cleanup, OOM sweep")
        print("PASS owned-output alias ledger: [p,old,q], [p,p,q], [q,p,p], factory result vs outputs; each allocation freed exactly once")
        print("PASS conditional owned outputs: bool/int/pointer policies, ineligible poison/freed slots, direct owned results, fatal validation")


if __name__ == "__main__":
    main()
