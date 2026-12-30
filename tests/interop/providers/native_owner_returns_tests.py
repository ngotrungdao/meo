#!/usr/bin/env python3
"""Internal typed resource returns, pending cleanup and view identity."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import tempfile

from tests.support.test_support import allocation_sites, build_windows_executable, run_command

HERE = TESTS
HEADER = """#include <stdint.h>
void accounting_control(int);
uint8_t *acquire(void);
uint8_t *numbered(int);
void open_child(const uint8_t *, uint8_t **, int);
_Bool take_and_open(uint8_t *, uint8_t **);
int order(void);
void fail_after(int);
void before_move(void);
void after_move(void);
void release(uint8_t *);
int read_byte(const uint8_t *);
void change_byte(uint8_t *);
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
void fail_after(int n) { fail_at = attempts + n; }
static unsigned move_attempts, move_releases;
void before_move(void) { move_attempts = attempts; move_releases = released; }
void after_move(void) {
    if (attempts != move_attempts || released != move_releases + 1) abort();
}
static void verify_handles(void) {
    unsigned live = 0;
    for (unsigned i = 0; i < 64; ++i) live += handles[i] != NULL;
    if (live || acquired != released) {
        fprintf(stderr, "native handles: %u acquired, %u released\\n", acquired, released);
        probe_exit(97);
    }
}
static unsigned require_live(const uint8_t *p, const char *action) {
    for (unsigned i = 0; i < 64; ++i)
        if (p && handles[i] == p) return i;
    fprintf(stderr, "native handles: invalid %s\\n", action);
    probe_exit(97);
    return 0;
}
static uint8_t *track_handle(uint8_t *p) {
    if (!p) return NULL;
    if (!acquired && atexit(verify_handles)) abort();
    for (unsigned i = 0; i < 64; ++i) {
        if (handles[i]) continue;
        handles[i] = p;
        ++acquired;
        return p;
    }
    abort();
}
uint8_t *acquire(void) { return track_handle(calloc(1, 1)); }
/* A static token makes these failures invisible to heap leak detection. */
static uint8_t token;
void accounting_control(int mode) {
    track_handle(&token);
    if (mode == 1) return;
    release(&token);
    if (mode == 2) release(&token);
    if (mode == 3) (void)read_byte(&token);
}
/* The composition fixture assigns distinct nonzero digits to live handles. */
static unsigned tags[64], providers[64], trace;
uint8_t *numbered(int tag) {
    uint8_t *p = acquire();
    if (!p) return NULL;
    *p = (uint8_t)tag;
    for (unsigned i = 0; i < 64; ++i)
        if (handles[i] == p) tags[i] = tag;
    return p;
}
void open_child(const uint8_t *parent, uint8_t **child, int tag) {
    require_live(parent, "read");
    *child = numbered(tag);
    if (!*child) return;
    for (unsigned i = 0; i < 64; ++i)
        if (handles[i] == *child) providers[i] = *parent;
}
_Bool take_and_open(uint8_t *p, uint8_t **out) {
    (void)p; (void)out; abort(); /* Must be rejected before native entry. */
}
int order(void) { int value = (int)trace; trace = 0; return value; }
void release(uint8_t *p) {
    unsigned i = require_live(p, "release");
    if (tags[i]) {
        for (unsigned j = 0; j < 64; ++j)
            if (providers[j] == tags[i]) abort();
        trace = trace * 10 + tags[i];
        tags[i] = providers[i] = 0;
    }
    handles[i] = NULL;
    ++released;
    if (p != &token) free(p);
}
void change_byte(uint8_t *p) { require_live(p, "write"); *p = 57; }
int read_byte(const uint8_t *p) { require_live(p, "read"); return *p; }
void refill(uint8_t **p) { *p = acquire(); }
_Bool consume(uint8_t *p, _Bool yes) { require_live(p, "consume"); if (yes) release(p); return yes; }
const uint8_t *acquire_const(void) { return acquire(); }
void release_const(const uint8_t *p) { release((uint8_t *)p); }
int release_status(uint8_t *p) { release(p); return 5; }
uint8_t *duplicate(const uint8_t *p) { uint8_t *q = acquire(); if (q) *q = read_byte(p); return q; }
_Bool take_with_read(uint8_t *a, const uint8_t *b, _Bool yes) {
    (void)read_byte(b); return consume(a, yes);
}
void refill_pair(uint8_t **a, uint8_t **b) { *a = acquire(); *b = acquire(); }
void alias_outputs(uint8_t **a, uint8_t **b) { *a = acquire(); *b = *a; }
"""
DECL = "import std.console { print }; " + '''extern "C" c_owned uint8 acquire();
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
# A weak class reference can expose a resource owned by that class. The
# resource itself cannot be passed from a strong local to a Meo function.
HANDLE = DECL + """
extern "C" void change_byte(c_inout uint8 v_p);
class Handle { NativeResource<release> e_item; }
"""
PARAMETERS = HANDLE + """
T observe<T : value>(Handle w_x, T v_arg) {
    if (w_x?.e_item.isOpen() != true) { print("unexpected"); }
    return v_arg;
}
class Access {
    static void change<T : value>(Handle w_x, T v_arg) {
        changeByte(w_x);
    }
}
void inspectOptional(Handle w_x) {
    print(w_x == null);
    if (w_x == null) { print("absent"); return; }
    unsafe { print(w_x?.e_item.copyUtf8Z(1)); }
}
int64 peek(Handle w_x) {
    if (w_x?.e_item.isOpen() == true) { unsafe { return read_byte(w_x?.e_item); } }
    return -1;
}
void changeByte(Handle w_x) { unsafe {
    change_byte(w_x?.e_item);
    print(peek(w_x));
} }
int64 pairRead(Handle w_a, Handle w_b) {
    return peek(w_a) + peek(w_b);
}
exception Trouble {}
int64 interrupt() { throw Trouble(); }
void checkArg(Handle w_x, int64 v_code) { throw Trouble(); }
void main() { unsafe {
    Handle s_a = new Handle(); Handle w_a = s_a; refill(s_a.e_item);
    Handle s_b = new Handle(); Handle w_b = s_b; refill(s_b.e_item);
    inspectOptional(null);
    inspectOptional(w_a);
    Access.change(w_a, 1);
    if (observe(w_a, "ok") != "ok") { print("unexpected"); }
    if (observe<int64>(w_a, 7) != 7) { print("unexpected"); }
    print(pairRead(w_a, w_a));
    try { checkArg(w_a, interrupt()); }
    catch (Trouble v_e) { print(s_a.e_item.isOpen()); }
    try { checkArg(w_a, 1); }
    catch (Trouble v_error) { print(peek(w_a)); }
    s_b.e_item = transfer s_a.e_item;
    print(peek(w_a)); print(peek(w_b));
    refill(s_a.e_item);
    print(peek(w_a));
    int64 v_i = 0;
    while (v_i < 1000) {
        if (pairRead(w_a, w_b) != 57) { print("incorrect"); }
        v_i = v_i + 1;
    }
} }
"""
CANCEL_AFTER_ACCESS = HANDLE + """
void inspect(Handle w_data) { print(w_data == null || w_data?.e_item.isOpen()); }
void inspectBeforeYield<T : value>(Handle w_data, T v_label) {
    inspect(w_data);
}
class Owner { Task<void> e_child; }
void main() {
    Owner s_parent = new Owner();
    s_parent.e_child = async {
        unsafe {
            Handle s_a = new Handle(); Handle w_a = s_a; refill(s_a.e_item);
            inspect(w_a);
            s_a.e_item.close();
            inspect(w_a);
            inspect(null);
            refill(s_a.e_item);
            try { inspectBeforeYield(w_a, "ready"); yield(); print("unexpected"); }
            finally { print("cleanup"); }
        }
    };
    yield();
    s_parent.e_child = null;
    yield();
    print(s_parent.e_child == null);
}
"""
CANCEL_TRANSFER = DECL + """
class Owner { Task<void> e_child; }
NativeResource<release> pauseBeforeReturn() { unsafe {
    NativeResource s_next = new NativeResource(acquire(), release);
    try { yield(); return transfer s_next; }
    finally { print("callee"); }
} }
void main() {
    Owner s_parent = new Owner();
    s_parent.e_child = async { unsafe {
        NativeResource s_dst = new NativeResource(acquire(), release);
        NativeView s_old = new NativeView(s_dst, 0, 1);
        s_old[0] = 61;
        try { s_dst = transfer pauseBeforeReturn(); print("unexpected"); }
        finally { print(s_old[0]); }
    } };
    yield();
    s_parent.e_child = null;
    yield();
    print(s_parent.e_child == null);
}
"""
WEAK_FAILURE = HANDLE + """
extern "C" void fail_after(c_int v_n);
void main() { unsafe {
    Handle s_a = new Handle();
    Handle s_b = new Handle();
    refill(s_a.e_item);
    refill(s_b.e_item);
    int64 v_step = 1;
    while (v_step <= 2) {
        try {
            fail_after(v_step);
            Handle w_a = s_a;
            Handle w_b = s_b;
            print("unexpected");
        }
        catch (OutOfMemoryException v_oom) { print(s_a.e_item.isOpen()); print(s_b.e_item.isOpen()); }
        v_step = v_step + 1;
    }
} }
"""
REASSIGN = DECL + '''extern "C" void before_move();
extern "C" void after_move();
void main() { unsafe {
    NativeResource s_dst = new NativeResource(acquire(), release);
    NativeResource s_src = new NativeResource(acquire(), release);
    NativeView s_live = new NativeView(s_src, 0, 1);
    s_live[0] = 73;
    s_dst = transfer s_src;
    print(s_src.isOpen()); print(s_live[0]); print(read_byte(s_dst));
    s_src = transfer s_dst;
    print(s_live[0]);
    int64 v_round = 0;
    while (v_round < 10000) {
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
NativeResource<release> chain() { unsafe { return transfer make(); } }
int64 badArg() { throw Problem(8); }
NativeResource<release> withArg(int64 v_arg) { unsafe { return transfer make(); } }
NativeResource<release> failedArg() { unsafe {
    try { return transfer withArg(badArg()); }
    catch (Problem v_problem) { print(v_problem.v_code); return transfer make(); }
} }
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
    try { s_pair.e_r = transfer s_next; }
    catch (OutOfMemoryException v_oom) {
        print(s_next.isOpen());
        print(s_old[0]);
        print(read_byte(s_holder.e_r));
        return;
    }
    print(s_next.isOpen());
    print(read_byte(s_pair.e_r));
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
        source, output = root / "program.meo", root / "program.c"
        (root / "api.h").write_text(HEADER)
        (root / "api.c").write_text(PROVIDER)
        compiler, cc = args.compiler.resolve(), args.cc.resolve()
        def checked(command):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status}\n{text}")
            return text
        probe = root / ("probe.exe" if os.name == "nt" else "probe")
        flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_EXAMPLE_NATIVE_PROBE", "-DMEO_COUNT_ATTEMPTS"]
        if args.asan:
            flags += ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
        def build_probe(program):
            source.write_text(program)
            checked([compiler, "--emit-c", "--c-header", root / "api.h", source, output])
            if os.name == "nt":
                build_windows_executable(compiler, probe, [HERE / "memory/allocations/providers/allocation_probe.c"],
                                         root, include_dirs=[root], extra_flags=flags)
            else:
                checked([cc, *flags, "-I", root, HERE / "memory/allocations/providers/allocation_probe.c", "-o", probe])

        for mode, diagnostic in enumerate(("", "1 acquired, 0 released", "invalid release", "invalid read")):
            build_probe('extern "C" void accounting_control(c_int v_mode);\n'
                        'void main() { unsafe { accounting_control(' + str(mode) + '); } }')
            status, text = run_command([probe], root)
            if (status, text) != ((97, "native handles: " + diagnostic) if mode else (0, "")):
                raise RuntimeError(f"native accounting control {mode}: {status}\n{text}")
        print("Native accounting passed clean, leak, duplicate release and stale read controls")
        build_probe(REASSIGN)
        moved = "false\n73\n73\n73\nfalse\ntrue\n0"
        # Failure 2 is a null destination factory result. A closed destination is valid.
        if checked([probe]) != moved or checked([probe, 2]) != moved:
            raise RuntimeError("incorrect local replacement or view identity")
        for attempt in (1, 3):
            status, text = run_command([probe, attempt], root)
            if status != 1 or "MEO object allocation" not in text or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free", text):
                raise RuntimeError(f"local owner acquisition failure {attempt}: {status}\n{text}")
        # Observe releases before the next scope exits. The provider also
        # rejects duplicate or missing releases on every failed allocation.
        build_probe(DECL + (HERE / "interop/providers/runtime/native_iterator_lifetime.meo").read_text())
        if checked([probe]) != "7\n7\n7\n7":
            raise RuntimeError("incorrect iterator release timing")
        for attempt in allocation_sites(probe, root):
            status, text = run_command([probe, attempt], root)
            # A null result from numbered() creates a closed local. Its
            # attempted transfer must fail before the cursor can use it.
            if status != 1 or not re.search(r"failed|MEO native resource is closed", text) or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free|native handles:", text):
                raise RuntimeError(f"iterator allocation failure {attempt}: {status}\n{text}")
        print(f"Iterator release checks passed through {attempt} allocation failures")
        composition = DECL + (HERE / "interop/providers/runtime/native_composition.meo").read_text()
        build_probe(composition)
        result = checked([probe])
        if result != "4\n643215\n321\n9\n4\n4\n327\n1\n328":
            raise RuntimeError(f"incorrect resource destruction order {result!r}")
        build_probe(composition.partition("void main()")[0] + """
void main() { unsafe {
    Tree s_tree = new Tree();
    s_tree.e_session = new Session(false);
    print(read_byte(s_tree.e_session?.e_row));
    print(read_byte(s_tree.e_session?.e_peer));
    s_tree.e_session = null;
    print(order());
} }
""")
        for attempt in allocation_sites(probe, root):
            status, text = run_command([probe, attempt], root)
            if status == 0 and text == "3\n4\n4321":
                continue
            if status != 1 or not re.search(
                    r"MEO ((?:object|string|native buffer) allocation|embedded object allocation|weak reference|weak handle acquisition|"
                    r"exception storage|native resource is closed|native resource dependency)", text) or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free|native handles:", text):
                raise RuntimeError(f"composition allocation {attempt}: {status}\n{text}")
        print(f"Resource composition: {attempt} allocation failures")
        matrix = DECL + (HERE / "interop/resources/runtime/native_transfer_matrix.meo").read_text()
        build_probe(matrix)
        result = checked([probe])
        if result != "73\nfalse\n73\n73\n73\n73\nfalse\n73\n41\n41\n0\n5":
            raise RuntimeError(f"incorrect transfer matrix {result!r}")
        wrapper = DECL + (HERE / "interop/resources/runtime/native_resource_wrapper.meo").read_text()
        build_probe(wrapper)
        result = checked([probe])
        if result != "caught\n0\n42\ntrue\ntrue\n0\nfalse\nfalse":
            raise RuntimeError(f"incorrect class ownership {result!r}")
        # Keep this path free of explicit failure injection and catch handlers
        # so each successful allocation in the wrapper can fail in turn.
        build_probe(wrapper.partition("void main()")[0] + """
class Factory {
    static NativeResource<release> make() { unsafe {
        NativeResource s_value = new NativeResource(acquire(), release);
        return transfer s_value;
    } }
}
class Guard { NativeResource<release> e_item; }
alias Observe = void Function();
void missingObserver() { print(99); }
bool inspectGuard(Guard w_arg) { return w_arg?.e_item.isOpen(); }
bool forwardGuard(Guard w_arg) { return inspectGuard(w_arg); }
void main() { unsafe {
    Guard s_guard = new Guard();
    Guard w_observer = s_guard;
    s_guard.e_item = transfer Factory.make();
    bool v_ready = w_observer?.e_item.isOpen();
    if (v_ready) { print(read_byte(s_guard.e_item)); }
    else { print(0); }
    s_guard.e_item.close();
    print(w_observer?.e_item.isOpen());
    Observe v_saved = missingObserver;
    {
        Guard s_inner = new Guard();
        w_observer = s_inner;
        Observe s_observe = () { print(forwardGuard(w_observer)); };
        v_saved = s_observe;
        w_observer = s_guard;
        s_observe();
        w_observer = s_inner;
    }
    print(w_observer == null);
    v_saved();
    Derived s_parent = new Derived(false);
    print(read_byte(s_parent.e_other));
    Outer s_outer = new Outer();
    s_outer.e_box = new Box();
    s_outer.e_box?.e_r = transfer Factory.make();
    s_parent.e_r = transfer s_outer.e_box?.take();
    NativeResource s_final = new NativeResource(transfer s_parent.forward());
    s_outer.e_box?.e_r = transfer s_final;
    s_final = transfer s_outer.e_box?.e_r;
    s_final = transfer Factory.make();
    s_outer.e_box?.e_r = transfer s_final;
    s_final = transfer s_outer.e_box?.take();
    print(read_byte(s_final));
} }
""")
        for attempt in allocation_sites(probe, root):
            status, text = run_command([probe, attempt], root)
            if status == 0 and text == "0\nfalse\nfalse\ntrue\n0\n0":
                continue
            # A null C factory result produces a closed resource.
            if status != 1 or not re.search(r"MEO ((?:object|string|native buffer) allocation|weak reference|weak handle acquisition|exception storage|native resource is closed)", text) or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free|native handles:", text):
                raise RuntimeError(f"wrapper allocation {attempt}: {status}\n{text}")
        print(f"Resource wrapper: {attempt} allocation failures")
        build_probe(PARAMETERS)
        if checked([probe]) != "true\nabsent\nfalse\n\n57\n114\ntrue\n57\n-1\n57\n0":
            raise RuntimeError("incorrect weak access, forwarding, exception or owner state")
        build_probe(PARAMETERS.partition("void main()")[0] + """
void interruptAccess<T : value>(Handle w_r, T v_label) {
    try { throw Trouble(); }
    finally { print(observe(w_r, v_label)); }
}
void main() { unsafe {
    Handle s_a = new Handle(); Handle w_a = s_a; refill(s_a.e_item);
    Access.change<int64>(w_a, 1);
    try { interruptAccess(w_a, "cop" + "ied"); }
    catch (Trouble v_error) { if (s_a.e_item.isOpen() == false) { print("unexpected close"); } }
    print(peek(w_a));
} }
""")
        if checked([probe]) != "57\ncopied\n57":
            raise RuntimeError("generic parameter changed the resource owner")
        for attempt in allocation_sites(probe, root):
            status, text = run_command([probe, attempt], root)
            # Trouble remains primary if forwarding in finally runs out of memory.
            # The last read must still see the caller's original handle.
            secondary = "MEO secondary exception in finally: OutOfMemoryException"
            if status == 0 and text in ("57\ncopied\n57", f"{secondary}\n57\n57",
                                         f"57\n{secondary}\n57"):
                continue
            if status != 1 or "MEO " not in text or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free|native handles:", text):
                raise RuntimeError(f"generic resource allocation {attempt}: {status}\n{text}")
        print(f"Generic resource parameters: {attempt} allocation failures")
        # The caller can suspend once weak arguments have gone out of scope.
        # Check coroutine stacks with the heap and native ledgers outside ASan.
        if not args.asan:
            build_probe(composition.partition("void main()")[0] + """
class Tasks { Task<void> e_job; }
void main() {
    Tasks s_tasks = new Tasks();
    s_tasks.e_job = async {
        Session s_session = new Session(false);
        yield();
        print("unexpected");
    };
    yield();
    s_tasks.e_job = null;
    yield();
    unsafe { print(order()); }
}
""")
            if checked([probe]) != "4321":
                raise RuntimeError("unexpected composition cancellation order")
            build_probe(CANCEL_TRANSFER)
            result = checked([probe])
            if result != "callee\n61\ntrue":
                raise RuntimeError(f"incorrect interrupted transfer {result!r}")
            build_probe(CANCEL_AFTER_ACCESS)
            if checked([probe]) != "true\nfalse\ntrue\ntrue\ncleanup\ntrue":
                raise RuntimeError("incorrect weak liveness or cancellation cleanup")
        build_probe(WEAK_FAILURE)
        if checked([probe]) != "true\ntrue\ntrue\ntrue":
            raise RuntimeError("failed weak registration changed caller ownership")
        build_probe(PROGRAM)
        expected = ("false\n42\n42\nfalse\n42\n42\ntrue\nfalse\n0\nfalse\ntrue\nfalse\n0\n"
                    "false\n42\ntrue\nfalse\n42\n42\n42\nfalse\n0\n0\nfalse\n0\nfalse\n42\ntrue\n0\n5\n7\ntrue\n"
                    "8\nfalse\n42\ntrue\n9\n42\n42\nfalse\n0")
        if checked([probe]) != expected:
            raise RuntimeError("incorrect resource return result")
        recovered = 0
        for failure in allocation_sites(probe, root):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == expected:
                continue
            if status == 0 and text == expected.rsplit("\n", 2)[0] + "\ntrue\n42\n42":
                recovered += 1
                continue
            if status != 1 or not re.search(
                    r"MEO ((?:object|string|native buffer) allocation|weak reference|weak handle acquisition|"
                    r"exception storage|native resource is closed|native view invalid)", text):
                raise RuntimeError(f"failure {failure}: {status}\n{text}")
            if re.search(r"AddressSanitizer|runtime error:|live allocation|double free", text):
                raise RuntimeError(f"cleanup failure {failure}:\n{text}")
        if recovered != 1:
            raise RuntimeError(f"expected one failed replacement with preserved owners, got {recovered}")
        rejections = [
            ('''class Box { NativeResource<release_status> e_r; }
            void main() { unsafe {
                Box s_box = new Box();
                NativeResource s_dst = new NativeResource(null, release);
                s_dst = transfer s_box.e_r;
            } }''', "contracts do not match"),
            ('''NativeResource<release_status> get() { unsafe {
                NativeResource s_item = new NativeResource(acquire(), release_status);
                return transfer s_item;
            } }
            void main() { unsafe {
                NativeResource s_dst = new NativeResource(null, release);
                s_dst = transfer get();
            } }''', "contracts do not match"),
            ('void f(NativeResource<release> s_r) {} void main() {}', "requires a w_ name"),
            ('void f(NativeResource<release> w_r) { w_r.isOpen(); } void main() {}', "require '?.'"),
            ('void f(NativeResource<release> w_r) { w_r?.close(); } void main() {}', "cannot close"),
            ('class H { NativeResource<release> e_r; void f() { this.e_r.close(); } } void main() {}', "weak field access"),
            ('class H { void f(NativeResource<release> s_r) {} } void main() {}', "w_ name"),
            ('class H { void f(NativeResource<release> w_r) { yield(); } } void main() {}', "may suspend"),
            ('class H { void f(NativeResource<release> w_r) { w_r?.close(); } } void main() {}', "cannot close"),
            ('class H { NativeResource<release> e_r; NativeResource<release_status> f() { unsafe { return transfer this?.e_r; } } } void main() {}', "contracts do not match"),
            ('class H { NativeResource<release> e_r; NativeResource<release> f() { unsafe { return transfer this?.e_r; } } } void main() { H s_h = new H(); s_h.f(); }', "explicit transfer"),
            ('void f(NativeResource<release> w_r) { w_r = null; } void main() {}', "cannot replace"),
            ('void f(NativeResource<release> w_r) { unsafe { refill(w_r); } } void main() {}', "cannot replace"),
            ('void f(NativeResource<release> w_r) { unsafe { consume(transfer w_r, true); } } void main() {}',
             "cannot transfer"),
            ('NativeResource<release> f(NativeResource<release> w_r) { unsafe { return transfer w_r; } } void main() {}',
             "cannot transfer"),
            ('void f(NativeResource<release> w_r) { unsafe { NativeResource s_x = new NativeResource(transfer w_r); } } void main() {}',
             "cannot transfer"),
            ('void f(const NativeResource<release> w_r) { unsafe { NativeView s_v = new NativeView(w_r, 0, 1); s_v[0] = 2; } } void main() {}',
             "read-only NativeView"),
            ('extern "C" void modify(c_inout uint8 v_p); void f(const NativeResource<release> w_x) { unsafe { modify(w_x); } } void main() {}',
             "cannot be passed to mutable"),
            ('void f(const NativeResource<release> w_r) { yield(); } void main() {}', "may suspend"),
            ('void pause() { yield(); } void f(NativeResource<release> w_r) { pause(); } void main() {}', "may suspend"),
            ('void f(NativeResource<release_const> w_r) {} void main() {}', "mutable borrow requires"),
            ('void g(NativeResource<release> w_y) {} void f(const NativeResource<release> w_x) { g(w_x); } void main() {}',
             "read-only resource"),
            ('class Box { NativeResource<release> e_r; } void f(NativeResource<release> w_x) { Box s_b = new Box(); unsafe { s_b.e_r = transfer w_x; } } void main() {}',
             "cannot transfer"),
            ('void f(NativeResource<release> w_x) { Task<void> s_t = async { print(w_x?.isOpen()); }; } void main() {}',
             "cannot capture"),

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
        pair = '''class Pair {
            NativeResource<release> e_db;
            NativeResource<release> e_child dependsOn e_db;
        } '''
        for dependency in ["e_missing", "e_child", "e_later", "v_number"]:
            rejections.append(("class Bad { int64 v_number; NativeResource<release> e_child dependsOn "
                               + dependency + "; NativeResource<release> e_later; } void main() {}",
                               "must name an earlier NativeResource field"))
        for escape in ["s_dst = transfer s_pair.e_child;",
                       "s_other.e_db = transfer s_pair.e_child;",
                       "consume(transfer s_pair.e_child, true);",
                       "NativeResource s_x = new NativeResource(transfer s_pair.e_child);"]:
            rejections.append((pair + "void main() { unsafe { Pair s_pair = new Pair(); "
                               "Pair s_other = new Pair(); NativeResource s_dst = new NativeResource(null, release); "
                               + escape + " } }", "cannot transfer dependent resource"))
        rejections.append((pair + "NativeResource<release> bad(Pair w_p) { unsafe { return transfer w_p?.e_child; } } "
                           "void main() {}", "cannot transfer dependent resource"))
        rejections.append(("void inspect(const NativeResource<release> w_x) {} void main() { unsafe { "
                           "NativeResource s_a = new NativeResource(acquire(), release); inspect(s_a); } }",
                           "NativeResource does not support local weak aliases"))
        for parameters, args, error in [
            ("NativeResource<release> w_x, const NativeResource<release> w_y", "s_a, s_a", "conflicting resource"),
            ("NativeResource<release> w_x, NativeResource<release> w_y", "s_a, s_a", "conflicting resource"),
            ("const NativeResource<release> w_x", "transfer s_a", "cannot accept transfer"),
            ("const NativeResource<release_status> w_x", "s_a", "contracts do not match"),
        ]:
            if args == "transfer s_a":
                begin = "void main() { unsafe { NativeResource s_a = new NativeResource(acquire(), release); "
                end = "} }"
            else:
                begin = "void forward(NativeResource<release> w_a) { "
                end = "} void main() {}"
                args = args.replace("s_a", "w_a")
            rejections.append((f"void f({parameters}) {{}} " + begin + f"f({args}); " + end, error))
            rejections.append((f"void f<T : value>({parameters}, T v_n) {{}} " + begin +
                               f"f({args}, 1); " + end, error))
        for body, error in [
            ("yield();", "may suspend"),
            ("pause();", "may suspend"),
            ("w_x?.close();", "cannot close"),
            ("w_x = null;", "cannot replace"),
            ("unsafe { consume(transfer w_x, true); }", "cannot transfer"),
            ("Task<void> s_t = async { print(w_x?.isOpen()); };", "cannot capture"),
            ("unsafe { NativeView s_v = new NativeView(w_x, 0, 1); s_v[0] = 2; }", "read-only"),
        ]:
            rejections.append(("void pause() { yield(); } "
                               "void f<T : value>(const NativeResource<release> w_x, T v_n) { "
                               + body + " } void main() { f<int64>(null, 1); }", error))
        rejections.append(("void f<T : value>(NativeResource<T> w_x) {} void main() {}",
                           "concrete release function"))
        for program, diagnostic in rejections:
            source.write_text(DECL + program)
            status, text = run_command(
                [compiler, "--emit-c", "--c-header", root / "api.h", source, output], root)
            if not status or diagnostic not in text:
                raise RuntimeError(f"expected {diagnostic}: {status}\n{text}")
        faults = [
            ('''class Box { NativeResource<release> e_r; }
            void main() { unsafe {
                Box s_box = new Box();
                Box w_alias = s_box;
                refill(s_box.e_r);
                w_alias?.e_r = transfer s_box.e_r;
            } }''', "MEO overlapping native resource move"),
            ('''class Box { NativeResource<release> e_r; }
            void main() { unsafe {
                Box s_box = new Box();
                NativeResource s_dst = new NativeResource(acquire(), release);
                NativeView s_old = new NativeView(s_dst, 0, 1);
                refill(s_box.e_r);
                s_dst = transfer s_box.e_r;
                refill(s_box.e_r);
                print(s_old[0]);
            } }''', "MEO native view invalid"),
            ('''class Box { NativeResource<release> e_r; }
            class Parent { Box e_box; }
            bool drop(Parent w_parent) { w_parent?.e_box = null; return true; }
            void main() { unsafe {
                Parent s_parent = new Parent();
                Parent w_ref_parent = s_parent;
                s_parent.e_box = new Box();
                refill(s_parent.e_box?.e_r);
                consume(transfer s_parent.e_box?.e_r, drop(w_ref_parent));
            } }''', "MEO native resource receiver expired"),
            ('''class Handle { NativeResource<release> e_r; }
            void readOpen(Handle w_a) { unsafe { read_byte(w_a?.e_r); } }
            void main() { unsafe {
                Handle s_a = new Handle(); Handle w_a = s_a; refill(s_a.e_r);
                s_a.e_r.close();
                readOpen(w_a);
            } }''', "MEO native resource is closed"),
            ('''void main() { unsafe {
                NativeResource s_a = new NativeResource(acquire(), release);
                NativeResource s_b = new NativeResource(acquire(), release);
                NativeView s_old = new NativeView(s_a, 0, 1);
                s_a = transfer s_b;
                refill(s_b);
                print(s_old[0]); } }''', "MEO native view invalid"),
            ('''void main() { unsafe {
                NativeResource s_a = new NativeResource(acquire(), release);
                NativeResource s_b = new NativeResource(acquire(), release);
                bool v_close = true;
                if (v_close) { s_b.close(); }
                s_a = transfer s_b; } }''', "MEO native resource is closed"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_r; H w_alias = s_h; s_h.e_r = transfer w_alias?.e_r; } }''',
             "MEO overlapping native resource move"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                NativeView s_v = new NativeView(s_r, 0, 1);
                s_h.e_r = transfer s_r;
                NativeResource s_other = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_other; print(s_v[0]); } }''',
             "MEO native view invalid"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                H w_alias = s_h; refill_pair(s_h.e_r, w_alias?.e_r); } }''',
             "MEO native owned output aliases another resource"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(null, release);
                alias_outputs(s_h.e_r, s_r); } }''',
             "MEO native owned output aliases an owned handle"),
            ('''class H { NativeResource<release> e_r; }
                void main() { unsafe { H s_h = new H();
                NativeResource s_r = new NativeResource(acquire(), release);
                s_h.e_r = transfer s_r;
                H w_alias = s_h; take_with_read(transfer s_h.e_r, w_alias?.e_r, true); } }''',
             "MEO native transfer aliases another resource"),
        ]
        for operation in [
                "s_pair.e_db.close();",
                "s_pair.e_db = transfer s_dst;",
                "s_dst = transfer s_pair.e_db;",
                "consume(transfer s_pair.e_db, true);",
                "Pair w_alias = s_pair; w_alias?.e_db.close();",
                "Pair s_other = new Pair(); s_other.e_db = transfer s_pair.e_db;",
                "NativeResource s_take = new NativeResource(transfer s_pair.e_db);"]:
            faults.append((pair + "void main() { unsafe { Pair s_pair = new Pair(); "
                           "NativeResource s_dst = new NativeResource(acquire(), release); "
                           "refill(s_pair.e_db); refill(s_pair.e_child); " + operation + " } }",
                           "MEO native resource has live dependents"))
        faults.append((pair + "void main() { unsafe { Pair s_pair = new Pair(); refill(s_pair.e_child); } }",
                       "MEO native resource dependency must remain open"))
        faults.append((pair + "void main() { unsafe { Pair s_pair = new Pair(); refill(s_pair.e_db); "
                       "s_pair.e_child = transfer s_pair.e_db; } }",
                       "MEO native resource dependency must remain open"))
        faults.append(('extern "C" bool take_and_open(c_take_if_true uint8 v_p, c_owned_out uint8 v_out); '
                       + pair + "void main() { unsafe { Pair s_pair = new Pair(); refill(s_pair.e_db); "
                       "take_and_open(transfer s_pair.e_db, s_pair.e_child); } }",
                       "MEO native resource dependency must remain open"))
        for program, diagnostic in faults:
            build_probe(DECL + program)
            status, text = run_command([probe], root)
            if status != 1 or diagnostic not in text or re.search(
                    r"AddressSanitizer|runtime error:|live allocation|double free", text):
                raise RuntimeError(f"expected fatal {diagnostic}: {status}\n{text}")
        print(f"Native owner returns and fields: {failure} allocation failures, {len(rejections)} rejections")


if __name__ == "__main__":
    main()
