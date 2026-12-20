#!/usr/bin/env python3
"""Internal typed resource returns, pending cleanup and view identity."""
import argparse
import os
from pathlib import Path
import re
import tempfile

from test_support import build_windows_executable, run_command

HERE = Path(__file__).resolve().parent
HEADER = """#include <stdint.h>
uint8_t *acquire(void);
void before_move(void);
void after_move(void);
void release(uint8_t *);
int read_byte(const uint8_t *);
void refill(uint8_t **);
_Bool consume(uint8_t *, _Bool);
const uint8_t *acquire_const(void);
void release_const(const uint8_t *);
int release_status(uint8_t *);
uint8_t *duplicate(const uint8_t *);
_Bool take_with_read(uint8_t *, const uint8_t *, _Bool);
void refill_pair(uint8_t **, uint8_t **);
void alias_outputs(uint8_t **, uint8_t **);
"""
PROVIDER = """#include "api.h"
#include <stdlib.h>
/* Check the provider's handle identities independently of the heap ledger. */
static uint8_t *handles[64];
static unsigned acquired, released;
static unsigned move_attempts, move_releases;
void before_move(void) { move_attempts = attempts; move_releases = released; }
void after_move(void) {
    if (attempts != move_attempts || released != move_releases + 1) abort();
}
static void verify_handles(void) {
    if (acquired != released) {
        fprintf(stderr, "native handles: %u acquired, %u released\\n", acquired, released);
        probe_exit(97);
    }
}
uint8_t *acquire(void) {
    if (!acquired && atexit(verify_handles)) abort();
    uint8_t *p = calloc(1, 1);
    if (!p) return NULL;
    for (unsigned i = 0; i < 64; ++i) {
        if (handles[i]) continue;
        handles[i] = p;
        ++acquired;
        return p;
    }
    abort();
}
void release(uint8_t *p) {
    if (!p) abort();
    for (unsigned i = 0; i < 64; ++i) {
        if (handles[i] != p) continue;
        handles[i] = NULL;
        ++released;
        free(p);
        return;
    }
    abort();
}
int read_byte(const uint8_t *p) { return *p; }
void refill(uint8_t **p) { *p = acquire(); }
_Bool consume(uint8_t *p, _Bool yes) { if (yes) release(p); return yes; }
const uint8_t *acquire_const(void) { return acquire(); }
void release_const(const uint8_t *p) { release((uint8_t *)p); }
int release_status(uint8_t *p) { release(p); return 5; }
uint8_t *duplicate(const uint8_t *p) { uint8_t *q = acquire(); if (q) *q = *p; return q; }
_Bool take_with_read(uint8_t *a, const uint8_t *b, _Bool yes) {
    (void)*b; if (yes) release(a); return yes;
}
void refill_pair(uint8_t **a, uint8_t **b) { *a = acquire(); *b = acquire(); }
void alias_outputs(uint8_t **a, uint8_t **b) { *a = acquire(); *b = *a; }
"""
DECL = '''extern "C" c_owned uint8 acquire();
extern "C" void release(c_inout uint8 v_p);
extern "C" c_int read_byte(c_in uint8 v_p);
extern "C" void refill(c_owned_out uint8 v_p);
extern "C" bool consume(c_take_if_true uint8 v_p, bool v_yes);
extern "C" const c_owned uint8 acquire_const();
extern "C" void release_const(c_in uint8 v_p);
extern "C" c_int release_status(c_release_if_nonzero c_inout uint8 v_p);
extern "C" c_owned uint8 duplicate(c_in uint8 v_p);
extern "C" bool take_with_read(c_take_if_true uint8 v_a, c_in uint8 v_b, bool v_yes);
extern "C" void refill_pair(c_owned_out uint8 v_a, c_owned_out uint8 v_b);
extern "C" void alias_outputs(c_owned_out uint8 v_a, c_owned_out uint8 v_b);
'''
REASSIGN = DECL + '''void main() { unsafe {
    NativeResource s_dst = new NativeResource(acquire(), release);
    NativeResource s_src = new NativeResource(acquire(), release);
    NativeView s_live = new NativeView(s_src, 0, 1);
    s_live[0] = 73;
    s_dst = transfer s_src;
    print(s_src.isOpen()); print(s_live[0]); print(read_byte(s_dst));
    s_src = transfer s_dst;
    print(s_live[0]);
    int64 v_round = 0;
    while (v_round < 1000) {
        refill(s_dst);
        before_move();
        s_src = transfer s_dst;
        after_move();
        v_round = v_round + 1;
    }
    print(s_dst.isOpen()); print(s_src.isOpen());
    if (s_src.isOpen()) {
        NativeResource s_inner = new NativeResource(acquire(), release);
        s_src = transfer s_inner;
    }
    print(read_byte(s_src));
} }
'''
PROGRAM = DECL + '''
exception Problem { int64 v_code; }
class Holder { NativeResource<release> e_r; }
class OtherHolder { NativeResource<release_const> e_const; NativeResource<release_status> e_status; }
NativeResource<release> make() { unsafe {
    NativeResource s_r = new NativeResource(acquire(), release);
    NativeView s_v = new NativeView(s_r, 0, 1);
    s_v[0] = 42;
    try { return transfer s_r; }
    finally { print(s_r.isOpen()); print(s_v[0]); }
} }
NativeResource<release> interrupted() { unsafe {
    NativeResource s_new = new NativeResource(acquire(), release);
    try { return transfer s_new; }
    finally { throw Problem(9); }
} }
NativeResource<release> chain() { return transfer make(); }
int64 badArg() { throw Problem(8); }
NativeResource<release> withArg(int64 v_arg) { return transfer make(); }
NativeResource<release> failedArg() {
    try { return transfer withArg(badArg()); }
    catch (Problem v_problem) { print(v_problem.v_code); return transfer make(); }
}
NativeResource<release> fromField() { unsafe {
    Holder s_holder = new Holder();
    NativeResource s_value = new NativeResource(transfer make());
    s_holder.e_r = transfer s_value;
    return transfer s_holder.e_r;
} }
NativeResource<release_const> constResult() { unsafe {
    NativeResource s_const = new NativeResource(acquire_const(), release_const);
    return transfer s_const;
} }
NativeResource<release_status> statusResult() { unsafe {
    NativeResource s_status = new NativeResource(acquire(), release_status);
    return transfer s_status;
} }
NativeResource<release> caught() { unsafe {
    try {
        NativeResource s_first = new NativeResource(acquire(), release);
        try { return transfer s_first; } finally { throw Problem(7); }
    } catch (Problem v_problem) {
        print(v_problem.v_code);
        NativeResource s_second = new NativeResource(acquire(), release);
        return transfer s_second;
    }
} }
void main() { unsafe {
    NativeResource s_result = new NativeResource(transfer chain());
    NativeView s_result_view = new NativeView(s_result, 0, 1);
    print(s_result_view[0]);
    Holder s_holder = new Holder();
    s_holder.e_r = transfer s_result;
    print(s_result.isOpen()); print(s_result_view[0]);
    NativeResource s_back = new NativeResource(transfer s_holder.e_r);
    print(s_result_view[0]); print(s_back.isOpen());
    print(s_holder.e_r.isOpen());
    refill(s_holder.e_r);
    print(read_byte(s_holder.e_r)); print(consume(transfer s_holder.e_r, false));
    print(consume(transfer s_holder.e_r, true)); print(s_holder.e_r.isOpen());
    Holder s_empty = new Holder();
    refill(s_empty.e_r); print(read_byte(s_empty.e_r)); s_empty.e_r.close();
    s_holder.e_r = transfer make();
    print(s_holder.e_r.isOpen());
    s_holder.e_r = transfer make();
    print(read_byte(s_holder.e_r));
    NativeResource s_duplicate = new NativeResource(duplicate(s_holder.e_r), release);
    print(read_byte(s_duplicate));
    print(take_with_read(transfer s_holder.e_r, s_duplicate, false));
    s_holder.e_r.close();
    Holder s_pair = new Holder();
    refill_pair(s_holder.e_r, s_pair.e_r);
    print(read_byte(s_holder.e_r)); print(read_byte(s_pair.e_r));
    s_holder.e_r = transfer s_pair.e_r;
    print(s_pair.e_r.isOpen()); print(read_byte(s_holder.e_r));
    NativeResource s_field_return = new NativeResource(transfer fromField());
    print(s_field_return.isOpen());
    OtherHolder s_typed = new OtherHolder();
    s_typed.e_const = transfer constResult();
    print(read_byte(s_typed.e_const));
    s_typed.e_const.close();
    s_typed.e_status = transfer statusResult();
    print(s_typed.e_status.close() ?? 99);
    NativeResource s_other = new NativeResource(transfer caught());
    print(s_other.isOpen());
    NativeResource s_failed = new NativeResource(transfer failedArg());
    print(s_failed.isOpen());
    // A failed result must leave the old field and its existing view intact.
    NativeView s_old = new NativeView(s_failed, 0, 1);
    s_holder.e_r = transfer s_failed;
    try { s_holder.e_r = transfer interrupted(); }
    catch (Problem v_error) { print(v_error.v_code); }
    print(read_byte(s_holder.e_r));
    print(s_old[0]);
    // Failure to allocate the replacement wrapper must leave both owners intact.
    NativeResource s_next = new NativeResource(acquire(), release);
    try { s_holder.e_r = transfer s_next; }
    catch (OutOfMemoryException v_oom) {
        print(s_next.isOpen());
        print(s_old[0]);
        print(read_byte(s_holder.e_r));
        return;
    }
    print(s_next.isOpen());
    print(read_byte(s_holder.e_r));
} }
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="native-owner-return-") as directory:
        root = Path(directory)
        source, output = root / "program.vo4", root / "program.c"
        (root / "api.h").write_text(HEADER)
        (root / "api.c").write_text(PROVIDER)
        compiler, cc = args.compiler.resolve(), args.cc.resolve()
        def checked(command):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status}\n{text}")
            return text
        probe = root / ("probe.exe" if os.name == "nt" else "probe")
        flags = ["-DVO4_RUNTIME_VALIDATE", "-DVO4_EXAMPLE_NATIVE_PROBE"]
        if args.asan:
            flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        def build_probe(program):
            source.write_text(program)
            checked([compiler, "--emit-c", "--c-header", root / "api.h", source, output])
            if os.name == "nt":
                build_windows_executable(compiler, probe, [HERE / "allocation_probe.c"],
                                         root, include_dirs=[root], extra_flags=flags)
            else:
                checked([cc, *flags, "-I", root, HERE / "allocation_probe.c", "-o", probe])

        build_probe('extern "C" void before_move();\nextern "C" void after_move();\n' + REASSIGN)
        moved = "false\n73\n73\n73\nfalse\ntrue\n0"
        # Failure 2 is a null destination factory result. A closed destination is valid.
        if checked([probe]) != moved or checked([probe, 2]) != moved:
            raise RuntimeError("incorrect local replacement or view identity")
        for attempt in (1, 3):
            status, text = run_command([probe, attempt], root)
            if status != 1 or "VO4 object allocation" not in text or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free", text):
                raise RuntimeError(f"local owner acquisition failure {attempt}: {status}\n{text}")
        build_probe(PROGRAM)
        expected = ("false\n42\n42\nfalse\n42\n42\ntrue\nfalse\n0\nfalse\ntrue\nfalse\n0\n"
                    "false\n42\ntrue\nfalse\n42\n42\n42\nfalse\n0\n0\nfalse\n0\nfalse\n42\ntrue\n0\n5\n7\ntrue\n"
                    "8\nfalse\n42\ntrue\n9\n42\n42\nfalse\n0")
        if checked([probe]) != expected:
            raise RuntimeError("incorrect resource return result")
        recovered = 0
        for failure in range(1, 150):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == expected:
                break
            if status == 0 and text == expected.rsplit("\n", 2)[0] + "\ntrue\n42\n42":
                recovered += 1
                continue
            if status != 1 or not re.search(
                    r"VO4 (object allocation|weak reference|weak handle acquisition|"
                    r"exception storage|native resource is closed|native view invalid)", text):
                raise RuntimeError(f"failure {failure}: {status}\n{text}")
            if re.search(r"AddressSanitizer|runtime error:|live allocation|double free", text):
                raise RuntimeError(f"cleanup failure {failure}:\n{text}")
        else:
            raise RuntimeError("allocation sweep did not finish")
        if recovered != 1:
            raise RuntimeError(f"expected one failed replacement with preserved owners, got {recovered}")
        rejections = [
            ('''NativeResource<release> f() { unsafe {
                NativeResource s_r = new NativeResource(acquire(), release); return s_r;
            } } void main() {}''', "requires explicit transfer"),
            ('''NativeResource<release_const> f() { unsafe {
                NativeResource s_r = new NativeResource(acquire(), release); return transfer s_r;
            } } void main() {}''', "release contracts do not match"),
            ('''class H { NativeResource<release_const> e_r; }
            void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_r; } }''', "release contracts do not match"),
            ('''NativeResource<release_const> f() { unsafe {
                NativeResource s_r = new NativeResource(acquire_const(), release_const);
                return transfer s_r;
            } } void main() { unsafe { NativeResource s_r = new NativeResource(transfer f());
                consume(transfer s_r, true); } }''', "identical native pointee type and constness"),
            ('''export "C" NativeResource<release> f() { }
                void main() {}''', "internal top-level function"),
            ('''class H { NativeResource<read_byte> e_r; } void main() {}''',
             "requires an external release function"),
        ]
        for program, diagnostic in rejections:
            source.write_text(DECL + program)
            status, text = run_command(
                [compiler, "--emit-c", "--c-header", root / "api.h", source, output], root)
            if not status or diagnostic not in text:
                raise RuntimeError(f"expected {diagnostic}: {status}\n{text}")
        faults = [
            ('''void main() { unsafe {
                NativeResource s_a = new NativeResource(acquire(), release);
                NativeResource s_b = new NativeResource(acquire(), release);
                NativeView s_old = new NativeView(s_a, 0, 1);
                s_a = transfer s_b;
                refill(s_b);
                print(s_old[0]); } }''', "VO4 native view invalid"),
            ('''void main() { unsafe {
                NativeResource s_a = new NativeResource(acquire(), release);
                NativeResource s_b = new NativeResource(acquire(), release);
                bool v_close = true;
                if (v_close) { s_b.close(); }
                s_a = transfer s_b; } }''', "VO4 native resource is closed"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_r; s_h.e_r = transfer s_h.e_r; } }''',
             "VO4 overlapping native resource move"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                NativeView s_v = new NativeView(s_r, 0, 1);
                s_h.e_r = transfer s_r;
                NativeResource s_other = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_other; print(s_v[0]); } }''',
             "VO4 native view invalid"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                refill_pair(s_h.e_r, s_h.e_r); } }''',
             "VO4 native owned output aliases another resource"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(null, release);
                alias_outputs(s_h.e_r, s_r); } }''',
             "VO4 native owned output aliases an owned handle"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_r;
                take_with_read(transfer s_h.e_r, s_h.e_r, true); } }''',
             "VO4 native transfer aliases another resource"),
        ]
        for program, diagnostic in faults:
            build_probe(DECL + program)
            status, text = run_command([probe], root)
            if status != 1 or diagnostic not in text or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free", text):
                raise RuntimeError(f"expected fatal {diagnostic}: {status}\n{text}")
        print(f"Native owner returns and fields: {failure - 1} allocation failures, {len(rejections)} rejections")


if __name__ == "__main__":
    main()
