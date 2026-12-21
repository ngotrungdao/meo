#!/usr/bin/env python3
"""Owned T** outputs: exact ABI, immediate registration, and failure cleanup."""
import argparse
import json
import os
from pathlib import Path
import re
import tempfile

from native_resource_tests import (SCALARS, TYPED_DECL, TYPED_HEADER, TYPED_PROVIDER,
                                   STRUCT_DECL, STRUCT_HEADER, STRUCT_PROVIDER)
from test_support import build_windows_coff_archive, build_windows_executable, run_command

FIXTURES = Path(__file__).resolve().parent
DECL = "import std.console { print }; " + TYPED_DECL + STRUCT_DECL + '''
extern "C" c_int out_record(c_owned_out Record v_p, c_int v_mode);
extern "C" c_int out_const(const c_owned_out Record v_p);
extern "C" c_int out_pair(c_owned_out Record v_a, c_owned_out Record v_b, c_inout Record v_old, c_int v_mode);
extern "C" char4 out_bad_result(c_owned_out Record v_p);
extern "C" c_owned Record out_factory(c_owned_out Record v_p, c_int v_mode);
extern "C" c_owned Record out_factory_pair(c_owned_out Record v_a, c_owned_out Record v_b, c_inout Record v_old);
extern "C" c_int out_late(c_owned_out Record v_p, c_int v_status);
extern "C" c_int out_bad_borrow(c_owned_out Record v_p, c_inout Record v_old);
extern "C" void close_wrong(c_inout c_int v_p);
extern "C" void borrowed_slot(c_inout c_ptr Record v_p);
extern "C" c_owned Record open_tracked();
extern "C" void close_tracked(c_inout Record v_p);
extern "C" c_int out_triple(c_owned_out Record v_a, c_owned_out Record v_b, c_owned_out Record v_c, c_inout Record v_old, c_int v_mode);
extern "C" c_owned Record out_triple_factory(c_owned_out Record v_a, c_owned_out Record v_b, c_owned_out Record v_c, c_inout Record v_old, c_int v_mode);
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
    DECL += f'extern "C" c_int out_{vo}(c_owned_out {vo} v_p);\n'
    HEADER += f'int out_{vo}({c} **);\n'
    PROVIDER += f'int out_{vo}({c} **p) {{ if (!p || *p) abort(); *p = open_{vo}(1); return -1; }}\n'
for vo, c in (("c_char", "char"), ("c_int", "int")):
    DECL += (f'extern "C" c_int out_const_{vo}(const c_owned_out {vo} v_p); '
             f'extern "C" void close_out_const_{vo}(c_in {vo} v_p);\n')
    HEADER += f'int out_const_{vo}(const {c} **); void close_out_const_{vo}(const {c} *);\n'
    PROVIDER += (f'int out_const_{vo}(const {c} **p) {{ if (!p || *p) abort(); *p = open_{vo}(1); return -2; }} '
                 f'void close_out_const_{vo}(const {c} *p) {{ native_close((void *)p); }}\n')

DECL += '''
extern "C" bool out_cond_bool(c_owned_out_if_true Record v_yes, c_owned_out_if_false Record v_no, bool v_result);
extern "C" bool out_cond_const(const c_owned_out_if_true Record v_out);
extern "C" c_int out_cond_int(c_owned_out_if_zero Record v_zero, c_owned_out_if_nonzero Record v_nonzero, c_owned_out_if_eq(-7) Record v_eq, c_owned_out_if_ne(-7) Record v_ne, c_int v_result);
extern "C" NativePtr out_cond_pointer(c_owned_out_if_null Record v_null, c_owned_out_if_nonnull Record v_nonnull, c_int v_result);
extern "C" c_int out_cond_freed(c_owned_out_if_nonzero Record v_out);
extern "C" c_int out_cond_invalid(c_owned_out_if_nonzero Record v_out);
extern "C" c_int out_cond_bad_borrow(c_owned_out_if_nonzero Record v_out, c_inout char4 v_ch);
extern "C" c_owned Record out_cond_factory(c_owned_out_if_nonnull Record v_out, c_int v_mode);
extern "C" c_owned Record out_cond_transfer_factory(c_take_if_nonnull Record v_first, c_take_if_nonnull Record v_second, c_owned_out_if_nonnull Record v_a, c_owned_out_if_nonnull Record v_b, c_int v_mode);
extern "C" void out_void(c_owned_out Record v_out);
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
    data = json.loads((FIXTURES / "native_resource_cases.json").read_text())
    with tempfile.TemporaryDirectory(prefix="native-owned-out-") as directory:
        root = Path(directory)
        source, output = root / "program.vo4", root / "program.c"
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
                build_windows_executable(compiler, exe, [FIXTURES / "allocation_probe.c", archive],
                                         root, include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                checked([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", exe,
                         FIXTURES / "allocation_probe.c", archive, "-lm", "-pthread"])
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
exception Problem { int64 v_code; }
int64 fail_arg() { throw Problem(7); }
void throwing() { unsafe {
    NativeResource s_p = new NativeResource(null, close_record);
    out_record(s_p, 2); throw Problem(8);
} }
void main() { unsafe {
    NativeResource s_p = new NativeResource(null, close_record);
    print(s_p.isOpen()); print(out_record(s_p, 0)); print(s_p.isOpen());
    print(out_record(s_p, 4)); print(s_p.isOpen());
    print(out_record(s_p, 2)); print(s_p.isOpen());
    s_p.close(); s_p.close();
    print(out_record(s_p, 1)); s_p.close();
    try { out_late(s_p, fail_arg()); } catch (Problem v_e) { print(v_e.v_code); }
    NativeResource s_const = new NativeResource(null, close_const_record);
    print(out_const(s_const)); print(read_record(s_const));
    NativeResource s_old = new NativeResource(open_record(1), close_record);
    NativeResource s_a = new NativeResource(null, close_record);
    NativeResource s_b = new NativeResource(null, close_record);
    print(out_pair(s_a, s_b, s_old, 0));
    s_a.close(); s_b.close();
    NativeResource s_factory = new NativeResource(out_factory(s_a, 0), close_record);
    NativeResource s_cond_yes = new NativeResource(null, close_record);
    NativeResource s_cond_no = new NativeResource(null, close_record);
    out_cond_bool(s_cond_yes, s_cond_no, true);
    NativeResource s_cond_out = new NativeResource(null, close_record);
    NativeResource s_cond_factory = new NativeResource(out_cond_factory(s_cond_out, 1), close_record);
} try { throwing(); } catch (Problem v_later) { print(v_later.v_code); }
''' + "".join(
    f'unsafe {{ NativeResource s_{vo} = new NativeResource(null, close_{vo}); print(out_{vo}(s_{vo})); }}\n'
    for vo, _ in SCALARS) + "".join(
    f'unsafe {{ NativeResource s_const_{vo} = new NativeResource(null, close_out_const_{vo}); print(out_const_{vo}(s_const_{vo})); }}\n'
    for vo in ("c_char", "c_int")) + "}"
        exe = build(program)
        expected = ("false\n0\nfalse\n-7\nfalse\n-7\ntrue\n0\n7\n-8\n65\n-9\n8"
                    + "\n-1" * len(SCALARS) + "\n-2\n-2")
        status, text, _ = run(exe)
        if status or text != expected:
            raise RuntimeError(f"owned outputs/status failed: {status}\n{text}")
        for failure in range(1, 200):
            status, text, _ = run(exe, failure)
            if status == 0 and text == expected:
                break
            if status != 1 or not re.search(r"VO4 (object allocation|string allocation|native string allocation|exception storage|out of memory)", text):
                raise RuntimeError(f"allocation failure {failure}: {status}\n{text}")
        else:
            raise RuntimeError("owned-output allocation sweep exceeded limit")

        for operation, error, opened in (
            ("out_record(s_a, 1); out_record(s_a, 1);", "already open", 2),
            ("out_late(s_a, out_record(s_a, 1));", "already open", 2),
            ("out_record(s_a, 3);", "invalid Unicode scalar", 2),
            ("out_bad_result(s_a);", "invalid Unicode scalar", 2),
            ("out_bad_borrow(s_a, s_old);", "invalid Unicode scalar", 2),
            ("out_pair(s_a, s_b, s_old, 1);", "aliases an owned handle", 2),
            ("out_pair(s_a, s_b, s_old, 2);", "aliases an owned handle", 2),
            ("NativeResource s_f = new NativeResource(out_factory(s_a, 1), close_record);",
             "factory result aliases", 2),
            ("NativeResource s_f = new NativeResource(out_factory_pair(s_a, s_b, s_old), close_record);",
             "aliases an owned handle", 3),
        ):
            exe = build('''void main() { unsafe {
                NativeResource s_old = new NativeResource(open_record(1), close_record);
                NativeResource s_a = new NativeResource(null, close_record);
                NativeResource s_b = new NativeResource(null, close_record);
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
            ("print(out_triple(s_a, s_b, s_c, s_old, 0));", "aliases an owned handle", 3),
            ("print(out_triple(s_a, s_b, s_c, s_old, 1));", "aliases an owned handle", 3),
            ("print(out_triple(s_a, s_b, s_c, s_old, 2));", "aliases an owned handle", 3),
            ("print(out_triple(s_a, s_b, s_c, s_old, 3));", None, 4),
            ("NativeResource s_r = new NativeResource(out_triple_factory(s_a, s_b, s_c, s_old, 0), close_tracked);",
             "aliases an owned handle", 4),
            ("NativeResource s_r = new NativeResource(out_triple_factory(s_a, s_b, s_c, s_old, 1), close_tracked);",
             "factory result aliases", 4),
            ("NativeResource s_r = new NativeResource(out_triple_factory(s_a, s_b, s_c, s_old, 2), close_tracked);",
             "factory result aliases", 4),
            ("NativeResource s_r = new NativeResource(out_triple_factory(s_a, s_b, s_c, s_old, 3), close_tracked);",
             "factory result aliases", 3),
            ("NativeResource s_r = new NativeResource(out_triple_factory(s_a, s_b, s_c, s_old, 4), close_tracked); print(s_r.isOpen());",
             None, 5),
        ):
            exe = build('''void main() { unsafe {
                NativeResource s_old = new NativeResource(open_tracked(), close_tracked);
                NativeResource s_a = new NativeResource(null, close_tracked);
                NativeResource s_b = new NativeResource(null, close_tracked);
                NativeResource s_c = new NativeResource(null, close_tracked);
            ''' + operation + " print(s_a.isOpen()); print(s_b.isOpen()); print(s_c.isOpen()); print(99); } }")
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
            ("NativePtr v_p; out_record(v_p, 1);", "strong NativeResource"),
            ("NativeResource s_p = new NativeResource(null, close_record); out_pair(s_p, s_p, s_p, 0);", "more than once"),
            ("NativeResource s_a = new NativeResource(null, close_record); NativeResource s_b = new NativeResource(null, close_record); out_pair(s_a, s_b, s_a, 0);", "more than once"),
            ("NativeResource s_p = new NativeResource(null, close_const_record); out_record(s_p, 1);", "constness"),
            ("NativeResource s_p = new NativeResource(null, close_record); out_const(s_p);", "constness"),
            ("NativeResource s_p = new NativeResource(null, close_wrong); out_record(s_p, 1);", "pointee type"),
            ("NativeResource s_p = new NativeResource(null, close_nullable);", "exact typed pointer"),
            ("NativeResource s_p = new NativeResource(null, close_record); close_record(s_p);", "release function cannot borrow"),
            ("NativeResource s_p = new NativeResource(null, close_record); borrowed_slot(s_p);", "NativePtr or NativeConstPtr local"),
        ):
            source.write_text(DECL + "void main() { unsafe {" + body + "} }", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"missing rejection {error}: {text}")
        source.write_text(DECL + '''void main() {
            NativeResource s_p = new NativeResource(null, close_record); out_record(s_p, 1);
        }''', encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status == 0 or "requires an unsafe block" not in text:
            raise RuntimeError(f"unsafe ownership acquisition accepted: {text}")
        for parameter, error in (("c_owned_out c_int?", "cannot be nullable"),
                                 ("c_owned_out c_int[]", "cannot be an array"),
                                 ("c_owned_out NativePtr", "supported scalar type")):
            source.write_text(f'extern "C" c_int wrong({parameter} v_p); void main() {{}}',
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"invalid owned slot accepted: {parameter}\n{text}")
        # Header validation must reject either pointer level or pointee constness.
        source.write_text(DECL + '''void main() { unsafe {
            NativeResource s_p = new NativeResource(null, close_record); out_record(s_p, 1);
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
            NativeResource s_yes = new NativeResource(null, close_record);
            NativeResource s_no = new NativeResource(null, close_record);
            print(out_cond_bool(s_yes, s_no, true));
            print(s_yes.isOpen()); print(s_no.isOpen()); s_yes.close();
            print(out_cond_bool(s_yes, s_no, false));
            print(s_yes.isOpen()); print(s_no.isOpen()); s_no.close();
            NativeResource s_zero = new NativeResource(null, close_record);
            NativeResource s_nonzero = new NativeResource(null, close_record);
            NativeResource s_eq = new NativeResource(null, close_record);
            NativeResource s_ne = new NativeResource(null, close_record);
            print(out_cond_int(s_zero, s_nonzero, s_eq, s_ne, 0));
            print(s_zero.isOpen()); print(s_nonzero.isOpen()); print(s_eq.isOpen()); print(s_ne.isOpen());
            s_zero.close(); s_ne.close();
            print(out_cond_int(s_zero, s_nonzero, s_eq, s_ne, -7));
            print(s_zero.isOpen()); print(s_nonzero.isOpen()); print(s_eq.isOpen()); print(s_ne.isOpen());
            s_nonzero.close(); s_eq.close();
            NativeResource s_null = new NativeResource(null, close_record);
            NativeResource s_nonnull = new NativeResource(null, close_record);
            NativePtr v_null = out_cond_pointer(s_null, s_nonnull, 0);
            print(v_null == null); print(s_null.isOpen()); print(s_nonnull.isOpen()); s_null.close();
            NativePtr v_nonnull = out_cond_pointer(s_null, s_nonnull, 1);
            print(v_nonnull != null); print(s_null.isOpen()); print(s_nonnull.isOpen()); s_nonnull.close();
            NativeResource s_freed = new NativeResource(null, close_record);
            print(out_cond_freed(s_freed)); print(s_freed.isOpen());
            NativeResource s_factory_out = new NativeResource(null, close_record);
            NativeResource s_factory_null = new NativeResource(out_cond_factory(s_factory_out, 0), close_record);
            print(s_factory_null.isOpen()); print(s_factory_out.isOpen());
            NativeResource s_factory_out2 = new NativeResource(null, close_record);
            NativeResource s_factory = new NativeResource(out_cond_factory(s_factory_out2, 1), close_record);
            print(s_factory.isOpen()); print(s_factory_out2.isOpen());
            NativeResource s_const_cond = new NativeResource(null, close_const_record);
            print(out_cond_const(s_const_cond)); print(s_const_cond.isOpen()); s_const_cond.close();
            NativeResource s_fa = new NativeResource(open_record(1), close_record);
            NativeResource s_fb = new NativeResource(open_record(1), close_record);
            NativeResource s_oa = new NativeResource(null, close_record);
            NativeResource s_ob = new NativeResource(null, close_record);
            NativeResource s_fr0 = new NativeResource(
                out_cond_transfer_factory(transfer s_fa, transfer s_fb, s_oa, s_ob, 0), close_record);
            print(s_fa.isOpen()); print(s_fb.isOpen()); print(s_oa.isOpen()); print(s_ob.isOpen()); print(s_fr0.isOpen());
            NativeResource s_fc = new NativeResource(open_record(1), close_record);
            NativeResource s_fd = new NativeResource(open_record(1), close_record);
            NativeResource s_oc = new NativeResource(null, close_record);
            NativeResource s_od = new NativeResource(null, close_record);
            NativeResource s_fr1 = new NativeResource(
                out_cond_transfer_factory(transfer s_fc, transfer s_fd, s_oc, s_od, 1), close_record);
            print(s_fc.isOpen()); print(s_fd.isOpen()); print(s_oc.isOpen()); print(s_od.isOpen()); print(s_fr1.isOpen());
            NativeResource s_void_out = new NativeResource(null, close_record);
            out_void(s_void_out); print(s_void_out.isOpen()); s_void_out.close();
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
            ("NativeResource s_out = new NativeResource(null, close_record); "
             "NativeResource s_factory = new NativeResource(out_cond_factory(s_out, 2), close_record);",
             "factory result aliases", 1),
            ("NativeResource s_out = new NativeResource(null, close_record); out_cond_invalid(s_out);",
             "invalid Unicode scalar", 1),
            ("NativeResource s_out = new NativeResource(null, close_record); char4 v_ch = 'A'; "
             "out_cond_bad_borrow(s_out, v_ch);",
             "invalid Unicode scalar", 1),
        ):
            exe = build("void main() { unsafe {" + operation + "} }")
            status, text, events = run(exe)
            if status != 1 or error not in text or events.count("O") != opened:
                raise RuntimeError(f"conditional owned-output fatal {operation}: {status}\n{events}\n{text}")

        # Predicate/result incompatibilities are diagnosed before codegen.
        for declaration, error in (
            ('extern "C" c_int wrong(c_owned_out_if_true c_int v_p);', "require a bool"),
            ('extern "C" bool wrong(c_owned_out_if_zero c_int v_p);', "require an integer result"),
            ('extern "C" c_int wrong(c_owned_out_if_null c_int v_p);', "require a C pointer result"),
            ('extern "C" void wrong(c_owned_out_if_nonzero c_int v_p);', "require an integer result"),
        ):
            source.write_text(declaration + " void main() {}", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or error not in text:
                raise RuntimeError(f"invalid conditional output predicate accepted: {declaration}\n{text}")

        # Target C range checks are emitted for output literals as for transfers.
        source.write_text(DECL + ' extern "C" c_signed_char bad(c_owned_out_if_eq(128) Record v_p); void main() {}',
                          encoding="utf-8")
        header.write_text(original + "\nsigned char bad(struct Record **);\n")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        header.write_text(original)
        if status == 0 or "vo_native_transfer_literal_out_of_range" not in text:
            raise RuntimeError(f"header validation accepted out-of-range owned-output literal: {text}")

        source.write_text(DECL + '''void main() { unsafe {
            NativeResource s_a = new NativeResource(null, close_record);
            NativeResource s_b = new NativeResource(null, close_record);
            out_cond_bool(s_a, s_b, true);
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
