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
extern "C" void release(c_inout uint8 p);
extern "C" c_int read_byte(c_in uint8 p);
extern "C" void refill(c_owned_out uint8 p);
extern "C" bool consume(c_take_if_true uint8 p, bool yes);
extern "C" const c_owned uint8 acquire_const();
extern "C" void release_const(c_in uint8 p);
extern "C" c_int release_status(c_release_if_nonzero c_inout uint8 p);
extern "C" c_owned uint8 duplicate(c_in uint8 p);
extern "C" bool take_with_read(c_take_if_true uint8 aValue, c_in uint8 bValue, bool yes);
extern "C" void refill_pair(c_owned_out uint8 aValue, c_owned_out uint8 bValue);
extern "C" void alias_outputs(c_owned_out uint8 aValue, c_owned_out uint8 bValue);
'''
# A weak class reference can expose a resource owned by that class. The
# resource itself cannot be passed from a strong local to a Meo function.
HANDLE = DECL + """
extern "C" void change_byte(c_inout uint8 p);
class Handle { embed NativeResource<release> itemChild; }
"""
PARAMETERS = HANDLE + """
T observe<T : value>(weak Handle xView, T argValue) {
    if (xView?.itemChild.isOpen() != true) { print("unexpected"); }
    return argValue;
}
class Access {
    static void change<T : value>(weak Handle xView, T argValue) {
        changeByte(xView);
    }
}
void inspectOptional(weak Handle xView) {
    print(xView == null);
    if (xView == null) { print("absent"); return; }
    unsafe { print(xView?.itemChild.copyUtf8Z(1)); }
}
int64 peek(weak Handle xView) {
    if (xView?.itemChild.isOpen() == true) { unsafe { return read_byte(xView?.itemChild); } }
    return -1;
}
void changeByte(weak Handle xView) { unsafe {
    change_byte(xView?.itemChild);
    print(peek(xView));
} }
int64 pairRead(weak Handle aView, weak Handle bView) {
    return peek(aView) + peek(bView);
}
exception Trouble {}
int64 interrupt() { throw Trouble(); }
void checkArg(weak Handle xView, int64 codeValue) { throw Trouble(); }
void main() { unsafe {
    own Handle aOwner = new Handle(); weak Handle aView = &aOwner; refill(aOwner.itemChild);
    own Handle bOwner = new Handle(); weak Handle bView = &bOwner; refill(bOwner.itemChild);
    inspectOptional(null);
    inspectOptional(aView);
    Access.change(aView, 1);
    if (observe(aView, "ok") != "ok") { print("unexpected"); }
    if (observe<int64>(aView, 7) != 7) { print("unexpected"); }
    print(pairRead(aView, aView));
    try { checkArg(aView, interrupt()); }
    catch (Trouble e) { print(aOwner.itemChild.isOpen()); }
    try { checkArg(aView, 1); }
    catch (Trouble errorValue) { print(peek(aView)); }
    bOwner.itemChild = transfer aOwner.itemChild;
    print(peek(aView)); print(peek(bView));
    refill(aOwner.itemChild);
    print(peek(aView));
    int64 iValue = 0;
    while (iValue < 1000) {
        if (pairRead(aView, bView) != 57) { print("incorrect"); }
        iValue = iValue + 1;
    }
} }
"""
CANCEL_AFTER_ACCESS = HANDLE + """
void inspect(weak Handle dataView) { print(dataView == null || dataView?.itemChild.isOpen()); }
void inspectBeforeYield<T : value>(weak Handle dataView, T labelValue) {
    inspect(dataView);
}
class Owner { embed Task<void> childData; }
void main() {
    own Owner parentOwner = new Owner();
    parentOwner.childData = async {
        unsafe {
            own Handle aOwner = new Handle(); weak Handle aView = &aOwner; refill(aOwner.itemChild);
            inspect(aView);
            aOwner.itemChild.close();
            inspect(aView);
            inspect(null);
            refill(aOwner.itemChild);
            try { inspectBeforeYield(aView, "ready"); yield(); print("unexpected"); }
            finally { print("cleanup"); }
        }
    };
    yield();
    parentOwner.childData = null;
    yield();
    print(parentOwner.childData == null);
}
"""
CANCEL_TRANSFER = DECL + """
class Owner { embed Task<void> childData; }
NativeResource<release> pauseBeforeReturn() { unsafe {
    own NativeResource next = new NativeResource(acquire(), release);
    try { yield(); return transfer next; }
    finally { print("callee"); }
} }
void main() {
    own Owner parentOwner = new Owner();
    parentOwner.childData = async { unsafe {
        own NativeResource dst = new NativeResource(acquire(), release);
        own NativeView old = new NativeView(dst, 0, 1);
        old[0] = 61;
        try { dst = transfer pauseBeforeReturn(); print("unexpected"); }
        finally { print(old[0]); }
    } };
    yield();
    parentOwner.childData = null;
    yield();
    print(parentOwner.childData == null);
}
"""
WEAK_FAILURE = HANDLE + """
extern "C" void fail_after(c_int nValue);
void main() { unsafe {
    own Handle aOwner = new Handle();
    own Handle bOwner = new Handle();
    refill(aOwner.itemChild);
    refill(bOwner.itemChild);
    int64 stepValue = 1;
    while (stepValue <= 2) {
        try {
            fail_after(stepValue);
            weak Handle aView = &aOwner;
            weak Handle bView = &bOwner;
            print("unexpected");
        }
        catch (OutOfMemoryException oom) { print(aOwner.itemChild.isOpen()); print(bOwner.itemChild.isOpen()); }
        stepValue = stepValue + 1;
    }
} }
"""
REASSIGN = DECL + '''extern "C" void before_move();
extern "C" void after_move();
void main() { unsafe {
    own NativeResource dst = new NativeResource(acquire(), release);
    own NativeResource srcOwner = new NativeResource(acquire(), release);
    own NativeView liveOwner = new NativeView(srcOwner, 0, 1);
    liveOwner[0] = 73;
    dst = transfer srcOwner;
    print(srcOwner.isOpen()); print(liveOwner[0]); print(read_byte(dst));
    srcOwner = transfer dst;
    print(liveOwner[0]);
    int64 roundValue = 0;
    while (roundValue < 10000) {
        refill(dst);
        before_move();
        srcOwner = transfer dst;
        after_move();
        roundValue = roundValue + 1;
    }
    print(dst.isOpen()); print(srcOwner.isOpen());
    if (srcOwner.isOpen()) {
        own NativeResource innerOwner = new NativeResource(acquire(), release);
        srcOwner = transfer innerOwner;
    }
    print(read_byte(srcOwner));
} }
'''
PROGRAM = DECL + '''
exception Problem { int64 codeValue; }
class Holder { embed NativeResource<release> r; }
class OtherHolder { embed NativeResource<release_const> constChild; embed NativeResource<release_status> status; }
NativeResource<release> make() { unsafe {
    own NativeResource rOwner = new NativeResource(acquire(), release);
    own NativeView v = new NativeView(rOwner, 0, 1);
    v[0] = 42;
    try { return transfer rOwner; }
    finally { print(rOwner.isOpen()); print(v[0]); }
} }
NativeResource<release> interrupted() { unsafe {
    own NativeResource newOwner = new NativeResource(acquire(), release);
    try { return transfer newOwner; }
    finally { throw Problem(9); }
} }
NativeResource<release> chain() { unsafe { return transfer make(); } }
int64 badArg() { throw Problem(8); }
NativeResource<release> withArg(int64 argValue) { unsafe { return transfer make(); } }
NativeResource<release> failedArg() { unsafe {
    try { return transfer withArg(badArg()); }
    catch (Problem problem) { print(problem.codeValue); return transfer make(); }
} }
NativeResource<release> fromField() { unsafe {
    own Holder holder = new Holder();
    own NativeResource valueOwner = new NativeResource(transfer make());
    holder.r = transfer valueOwner;
    return transfer holder.r;
} }
NativeResource<release_const> constResult() { unsafe {
    own NativeResource constOwner = new NativeResource(acquire_const(), release_const);
    return transfer constOwner;
} }
NativeResource<release_status> statusResult() { unsafe {
    own NativeResource statusOwner = new NativeResource(acquire(), release_status);
    return transfer statusOwner;
} }
NativeResource<release> caught() { unsafe {
    try {
        own NativeResource firstOwner = new NativeResource(acquire(), release);
        try { return transfer firstOwner; } finally { throw Problem(7); }
    } catch (Problem problem) {
        print(problem.codeValue);
        own NativeResource secondOwner = new NativeResource(acquire(), release);
        return transfer secondOwner;
    }
} }
void main() { unsafe {
    own NativeResource resultOwner = new NativeResource(transfer chain());
    own NativeView result_view = new NativeView(resultOwner, 0, 1);
    print(result_view[0]);
    own Holder holder = new Holder();
    holder.r = transfer resultOwner;
    print(resultOwner.isOpen()); print(result_view[0]);
    own NativeResource backOwner = new NativeResource(transfer holder.r);
    print(result_view[0]); print(backOwner.isOpen());
    print(holder.r.isOpen());
    refill(holder.r);
    print(read_byte(holder.r)); print(consume(transfer holder.r, false));
    print(consume(transfer holder.r, true)); print(holder.r.isOpen());
    own Holder emptyOwner = new Holder();
    refill(emptyOwner.r); print(read_byte(emptyOwner.r)); emptyOwner.r.close();
    holder.r = transfer make();
    print(holder.r.isOpen());
    holder.r = transfer make();
    print(read_byte(holder.r));
    own NativeResource duplicate = new NativeResource(duplicate(holder.r), release);
    print(read_byte(duplicate));
    print(take_with_read(transfer holder.r, duplicate, false));
    holder.r.close();
    own Holder pairOwner = new Holder();
    refill_pair(holder.r, pairOwner.r);
    print(read_byte(holder.r)); print(read_byte(pairOwner.r));
    holder.r = transfer pairOwner.r;
    print(pairOwner.r.isOpen()); print(read_byte(holder.r));
    own NativeResource field_return = new NativeResource(transfer fromField());
    print(field_return.isOpen());
    own OtherHolder typed = new OtherHolder();
    typed.constChild = transfer constResult();
    print(read_byte(typed.constChild));
    typed.constChild.close();
    typed.status = transfer statusResult();
    print(typed.status.close() ?? 99);
    own NativeResource otherOwner = new NativeResource(transfer caught());
    print(otherOwner.isOpen());
    own NativeResource failedOwner = new NativeResource(transfer failedArg());
    print(failedOwner.isOpen());
    // A failed result must leave the old field and its existing view intact.
    own NativeView old = new NativeView(failedOwner, 0, 1);
    holder.r = transfer failedOwner;
    try { holder.r = transfer interrupted(); }
    catch (Problem errorValue) { print(errorValue.codeValue); }
    print(read_byte(holder.r));
    print(old[0]);
    // Failure to allocate the replacement wrapper must leave both owners intact.
    own NativeResource next = new NativeResource(acquire(), release);
    try { pairOwner.r = transfer next; }
    catch (OutOfMemoryException oom) {
        print(next.isOpen());
        print(old[0]);
        print(read_byte(holder.r));
        return;
    }
    print(next.isOpen());
    print(read_byte(pairOwner.r));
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
            build_probe('extern "C" void accounting_control(c_int modeValue);\n'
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
    own Tree tree = new Tree();
    tree.sessionChild = new Session(false);
    print(read_byte(tree.sessionChild?.rowChild));
    print(read_byte(tree.sessionChild?.peerChild));
    tree.sessionChild = null;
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
        own NativeResource valueOwner = new NativeResource(acquire(), release);
        return transfer valueOwner;
    } }
}
class Guard { embed NativeResource<release> itemChild; }
alias Observe = void Function();
void missingObserver() { print(99); }
bool inspectGuard(weak Guard arg) { return arg?.itemChild.isOpen(); }
bool forwardGuard(weak Guard arg) { return inspectGuard(arg); }
void main() { unsafe {
    own Guard guard = new Guard();
    weak Guard observerView = &guard;
    guard.itemChild = transfer Factory.make();
    bool readyValue = observerView?.itemChild.isOpen();
    if (readyValue) { print(read_byte(guard.itemChild)); }
    else { print(0); }
    guard.itemChild.close();
    print(observerView?.itemChild.isOpen());
    Observe savedValue = missingObserver;
    {
        own Guard innerOwner = new Guard();
        observerView = innerOwner;
        own Observe observe = () { print(forwardGuard(observerView)); };
        savedValue = observe;
        observerView = guard;
        observe();
        observerView = innerOwner;
    }
    print(observerView == null);
    savedValue();
    own Derived parentOwner = new Derived(false);
    print(read_byte(parentOwner.other));
    own Outer outerOwner = new Outer();
    outerOwner.box = new Box();
    outerOwner.box?.r = transfer Factory.make();
    parentOwner.r = transfer outerOwner.box?.take();
    own NativeResource finalOwner = new NativeResource(transfer parentOwner.forward());
    outerOwner.box?.r = transfer finalOwner;
    finalOwner = transfer outerOwner.box?.r;
    finalOwner = transfer Factory.make();
    outerOwner.box?.r = transfer finalOwner;
    finalOwner = transfer outerOwner.box?.take();
    print(read_byte(finalOwner));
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
void interruptAccess<T : value>(weak Handle rView, T labelValue) {
    try { throw Trouble(); }
    finally { print(observe(rView, labelValue)); }
}
void main() { unsafe {
    own Handle aOwner = new Handle(); weak Handle aView = &aOwner; refill(aOwner.itemChild);
    Access.change<int64>(aView, 1);
    try { interruptAccess(aView, "cop" + "ied"); }
    catch (Trouble errorValue) { if (aOwner.itemChild.isOpen() == false) { print("unexpected close"); } }
    print(peek(aView));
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
class Tasks { embed Task<void> jobChild; }
void main() {
    own Tasks tasks = new Tasks();
    tasks.jobChild = async {
        own Session session = new Session(false);
        yield();
        print("unexpected");
    };
    yield();
    tasks.jobChild = null;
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
            ('''class Box { embed NativeResource<release_status> r; }
            void main() { unsafe {
                own Box boxOwner = new Box();
                own NativeResource dst = new NativeResource(null, release);
                dst = transfer boxOwner.r;
            } }''', "contracts do not match"),
            ('''NativeResource<release_status> get() { unsafe {
                own NativeResource itemOwner = new NativeResource(acquire(), release_status);
                return transfer itemOwner;
            } }
            void main() { unsafe {
                own NativeResource dst = new NativeResource(null, release);
                dst = transfer get();
            } }''', "contracts do not match"),
            ('void f(own NativeResource<release> rOwner) {} void main() {}', "ordinary parameters require values or weak references"),
            ('void f(weak NativeResource<release> rView) { rView.isOpen(); } void main() {}', "require '?.'"),
            ('void f(weak NativeResource<release> rView) { rView?.close(); } void main() {}', "cannot close"),
            ('class H { embed NativeResource<release> r; void f() { this.r.close(); } } void main() {}', "weak field access"),
            ('class H { void f(own NativeResource<release> rOwner) {} } void main() {}', "w_ name"),
            ('class H { void f(weak NativeResource<release> rView) { yield(); } } void main() {}', "may suspend"),
            ('class H { void f(weak NativeResource<release> rView) { rView?.close(); } } void main() {}', "cannot close"),
            ('class H { embed NativeResource<release> r; NativeResource<release_status> f() { unsafe { return transfer this?.r; } } } void main() {}', "contracts do not match"),
            ('class H { embed NativeResource<release> r; NativeResource<release> f() { unsafe { return transfer this?.r; } } } void main() { own H h = new H(); h.f(); }', "explicit transfer"),
            ('void f(weak NativeResource<release> rView) { rView = null; } void main() {}', "cannot replace"),
            ('void f(weak NativeResource<release> rView) { unsafe { refill(rView); } } void main() {}', "cannot replace"),
            ('void f(weak NativeResource<release> rView) { unsafe { consume(transfer rView, true); } } void main() {}',
             "cannot transfer"),
            ('NativeResource<release> f(weak NativeResource<release> rView) { unsafe { return transfer rView; } } void main() {}',
             "cannot transfer"),
            ('void f(weak NativeResource<release> rView) { unsafe { own NativeResource xOwner = new NativeResource(transfer rView); } } void main() {}',
             "cannot transfer"),
            ('void f(const weak NativeResource<release> rView) { unsafe { own NativeView v = new NativeView(rView, 0, 1); v[0] = 2; } } void main() {}',
             "read-only NativeView"),
            ('extern "C" void modify(c_inout uint8 p); void f(const weak NativeResource<release> xView) { unsafe { modify(xView); } } void main() {}',
             "cannot be passed to mutable"),
            ('void f(const weak NativeResource<release> rView) { yield(); } void main() {}', "may suspend"),
            ('void pause() { yield(); } void f(weak NativeResource<release> rView) { pause(); } void main() {}', "may suspend"),
            ('void f(weak NativeResource<release_const> rView) {} void main() {}', "mutable borrow requires"),
            ('void g(weak NativeResource<release> yView) {} void f(const weak NativeResource<release> xView) { g(xView); } void main() {}',
             "read-only resource"),
            ('class Box { embed NativeResource<release> r; } void f(weak NativeResource<release> xView) { own Box bOwner = new Box(); unsafe { bOwner.r = transfer xView; } } void main() {}',
             "cannot transfer"),
            ('void f(weak NativeResource<release> xView) { own Task<void> t = async { print(xView?.isOpen()); }; } void main() {}',
             "cannot capture"),

            ('''NativeResource<release> f() { unsafe {
                own NativeResource rOwner = new NativeResource(acquire(), release); return rOwner;
            } } void main() {}''', "requires explicit transfer"),
            ('''NativeResource<release_const> f() { unsafe {
                own NativeResource rOwner = new NativeResource(acquire(), release); return transfer rOwner;
            } } void main() {}''', "release contracts do not match"),
            ('''class H { embed NativeResource<release_const> r; }
            void main() { unsafe { own H h = new H();
                own NativeResource rOwner = new NativeResource(acquire(), release);
                h.r = transfer rOwner; } }''', "release contracts do not match"),
            ('''NativeResource<release_const> f() { unsafe {
                own NativeResource rOwner = new NativeResource(acquire_const(), release_const);
                return transfer rOwner;
            } } void main() { unsafe { own NativeResource rOwner = new NativeResource(transfer f());
                consume(transfer rOwner, true); } }''', "identical native pointee type and constness"),
            ('''export "C" NativeResource<release> f() { }
                void main() {}''', "internal top-level function"),
            ('''class H { embed NativeResource<read_byte> r; } void main() {}''',
             "requires an external release function"),
        ]
        pair = '''class Pair {
            embed NativeResource<release> dbChild;
            embed NativeResource<release> childData dependsOn dbChild;
        } '''
        for dependency in ["missing", "childData", "laterChild", "numberValue"]:
            rejections.append(("class Bad { int64 numberValue; embed NativeResource<release> childData dependsOn "
                               + dependency + "; embed NativeResource<release> laterChild; } void main() {}",
                               "must name an earlier NativeResource field"))
        for escape in ["dst = transfer pairOwner.childData;",
                       "otherOwner.dbChild = transfer pairOwner.childData;",
                       "consume(transfer pairOwner.childData, true);",
                       "own NativeResource xOwner = new NativeResource(transfer pairOwner.childData);"]:
            rejections.append((pair + "void main() { unsafe { own Pair pairOwner = new Pair(); "
                               "own Pair otherOwner = new Pair(); own NativeResource dst = new NativeResource(null, release); "
                               + escape + " } }", "cannot transfer dependent resource"))
        rejections.append((pair + "NativeResource<release> bad(weak Pair pView) { unsafe { return transfer pView?.childData; } } "
                           "void main() {}", "cannot transfer dependent resource"))
        rejections.append(("void inspect(const weak NativeResource<release> xView) {} void main() { unsafe { "
                           "own NativeResource aOwner = new NativeResource(acquire(), release); inspect(aOwner); } }",
                           "NativeResource does not support local weak aliases"))
        for parameters, args, error in [
            ("weak NativeResource<release> xView, const NativeResource<release> yView", "aOwner, aOwner", "conflicting resource"),
            ("weak NativeResource<release> xView, NativeResource<release> yView", "aOwner, aOwner", "conflicting resource"),
            ("const NativeResource<release> xView", "transfer aOwner", "cannot accept transfer"),
            ("const NativeResource<release_status> xView", "aOwner", "contracts do not match"),
        ]:
            if args == "transfer aOwner":
                begin = "void main() { unsafe { own NativeResource aOwner = new NativeResource(acquire(), release); "
                end = "} }"
            else:
                begin = "void forward(weak NativeResource<release> aView) { "
                end = "} void main() {}"
                args = args.replace("aOwner", "aView")
            rejections.append((f"void f({parameters}) {{}} " + begin + f"f({args}); " + end, error))
            rejections.append((f"void f<T : value>({parameters}, T nValue) {{}} " + begin +
                               f"f({args}, 1); " + end, error))
        for body, error in [
            ("yield();", "may suspend"),
            ("pause();", "may suspend"),
            ("xView?.close();", "cannot close"),
            ("xView = null;", "cannot replace"),
            ("unsafe { consume(transfer xView, true); }", "cannot transfer"),
            ("own Task<void> t = async { print(xView?.isOpen()); };", "cannot capture"),
            ("unsafe { own NativeView v = new NativeView(xView, 0, 1); v[0] = 2; }", "read-only"),
        ]:
            rejections.append(("void pause() { yield(); } "
                               "void f<T : value>(const weak NativeResource<release> xView, T nValue) { "
                               + body + " } void main() { f<int64>(null, 1); }", error))
        rejections.append(("void f<T : value>(weak NativeResource<T> xView) {} void main() {}",
                           "concrete release function"))
        for program, diagnostic in rejections:
            source.write_text(DECL + program)
            status, text = run_command(
                [compiler, "--emit-c", "--c-header", root / "api.h", source, output], root)
            if not status or diagnostic not in text:
                raise RuntimeError(f"expected {diagnostic}: {status}\n{text}")
        faults = [
            ('''class Box { embed NativeResource<release> r; }
            void main() { unsafe {
                own Box boxOwner = new Box();
                weak Box aliasView = &boxOwner;
                refill(boxOwner.r);
                aliasView?.r = transfer boxOwner.r;
            } }''', "MEO overlapping native resource move"),
            ('''class Box { embed NativeResource<release> r; }
            void main() { unsafe {
                own Box boxOwner = new Box();
                own NativeResource dst = new NativeResource(acquire(), release);
                own NativeView old = new NativeView(dst, 0, 1);
                refill(boxOwner.r);
                dst = transfer boxOwner.r;
                refill(boxOwner.r);
                print(old[0]);
            } }''', "MEO native view invalid"),
            ('''class Box { embed NativeResource<release> r; }
            class Parent { embed Box box; }
            bool drop(weak Parent parentView) { parentView?.box = null; return true; }
            void main() { unsafe {
                own Parent parentOwner = new Parent();
                weak Parent ref_parent = &parentOwner;
                parentOwner.box = new Box();
                refill(parentOwner.box?.r);
                consume(transfer parentOwner.box?.r, drop(ref_parent));
            } }''', "MEO native resource receiver expired"),
            ('''class Handle { embed NativeResource<release> r; }
            void readOpen(weak Handle aView) { unsafe { read_byte(aView?.r); } }
            void main() { unsafe {
                own Handle aOwner = new Handle(); weak Handle aView = &aOwner; refill(aOwner.r);
                aOwner.r.close();
                readOpen(aView);
            } }''', "MEO native resource is closed"),
            ('''void main() { unsafe {
                own NativeResource aOwner = new NativeResource(acquire(), release);
                own NativeResource bOwner = new NativeResource(acquire(), release);
                own NativeView old = new NativeView(aOwner, 0, 1);
                aOwner = transfer bOwner;
                refill(bOwner);
                print(old[0]); } }''', "MEO native view invalid"),
            ('''void main() { unsafe {
                own NativeResource aOwner = new NativeResource(acquire(), release);
                own NativeResource bOwner = new NativeResource(acquire(), release);
                bool closeValue = true;
                if (closeValue) { bOwner.close(); }
                aOwner = transfer bOwner; } }''', "MEO native resource is closed"),
            ('''class H { embed NativeResource<release> r; }
                void main() { unsafe { own H h = new H();
                own NativeResource rOwner = new NativeResource(acquire(), release);
                h.r = transfer rOwner; weak H aliasView = &h; h.r = transfer aliasView?.r; } }''',
             "MEO overlapping native resource move"),
            ('''class H { embed NativeResource<release> r; }
                void main() { unsafe { own H h = new H();
                own NativeResource rOwner = new NativeResource(acquire(), release);
                own NativeView v = new NativeView(rOwner, 0, 1);
                h.r = transfer rOwner;
                own NativeResource otherOwner = new NativeResource(acquire(), release);
                h.r = transfer otherOwner; print(v[0]); } }''',
             "MEO native view invalid"),
            ('''class H { embed NativeResource<release> r; }
                void main() { unsafe { own H h = new H();
                weak H aliasView = &h; refill_pair(h.r, aliasView?.r); } }''',
             "MEO native owned output aliases another resource"),
            ('''class H { embed NativeResource<release> r; }
                void main() { unsafe { own H h = new H();
                own NativeResource rOwner = new NativeResource(null, release);
                alias_outputs(h.r, rOwner); } }''',
             "MEO native owned output aliases an owned handle"),
            ('''class H { embed NativeResource<release> r; }
                void main() { unsafe { own H h = new H();
                own NativeResource rOwner = new NativeResource(acquire(), release);
                h.r = transfer rOwner;
                weak H aliasView = &h; take_with_read(transfer h.r, aliasView?.r, true); } }''',
             "MEO native transfer aliases another resource"),
        ]
        for operation in [
                "pairOwner.dbChild.close();",
                "pairOwner.dbChild = transfer dst;",
                "dst = transfer pairOwner.dbChild;",
                "consume(transfer pairOwner.dbChild, true);",
                "weak Pair aliasView = &pairOwner; aliasView?.dbChild.close();",
                "own Pair otherOwner = new Pair(); otherOwner.dbChild = transfer pairOwner.dbChild;",
                "own NativeResource takeOwner = new NativeResource(transfer pairOwner.dbChild);"]:
            faults.append((pair + "void main() { unsafe { own Pair pairOwner = new Pair(); "
                           "own NativeResource dst = new NativeResource(acquire(), release); "
                           "refill(pairOwner.dbChild); refill(pairOwner.childData); " + operation + " } }",
                           "MEO native resource has live dependents"))
        faults.append((pair + "void main() { unsafe { own Pair pairOwner = new Pair(); refill(pairOwner.childData); } }",
                       "MEO native resource dependency must remain open"))
        faults.append((pair + "void main() { unsafe { own Pair pairOwner = new Pair(); refill(pairOwner.dbChild); "
                       "pairOwner.childData = transfer pairOwner.dbChild; } }",
                       "MEO native resource dependency must remain open"))
        faults.append(('extern "C" bool take_and_open(c_take_if_true uint8 p, c_owned_out uint8 outValue); '
                       + pair + "void main() { unsafe { own Pair pairOwner = new Pair(); refill(pairOwner.dbChild); "
                       "take_and_open(transfer pairOwner.dbChild, pairOwner.childData); } }",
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
