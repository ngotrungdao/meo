#!/usr/bin/env python3
"""Static resource diagnostics, unknown states and retained runtime checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import tempfile

from tests.interop.providers.native_owner_returns_tests import DECL, HEADER
from tests.support.test_support import run_command

API = DECL + '''
extern "C" void take(c_take_always uint8 p);
extern "C" c_int status(c_take_if_eq(-7) uint8 p);
extern "C" NativePtr pointer(c_take_if_nonnull uint8 p);
extern "C" bool maybe(c_owned_out_if_true uint8 p);
extern "C" void change(c_inout bool flagValue);
extern "C" c_ptr int64 bad_worker(c_inout uint8 bytesValue, int64 sizeValue);
extern "C" const c_ptr int64 bad_arm(c_inout uint8 stateValue, uint64 idValue);
extern "C" int64 arm(c_inout uint8 stateValue, uint64 idValue);
extern "C" void mix(c_in uint8 inputValue, c_owned_out uint8 slotValue);
extern "C" void swap_mix(c_owned_out uint8 slotValue, c_in uint8 inputValue);
exception Failure {}
alias Action = void Function();
alias Reader = bool Function(weak Box);
class Box { embed NativeResource<release> r; embed NativeResource<release> other; }
interface Check { bool test(weak Box target); }
class Query implements Check {
    bool test(weak Box target) { return inspect(target); }
}
class CheckBase { virtual bool test(weak Box target) { return inspect(target); } }
class Update extends CheckBase {
    override bool test(weak Box target) { replace(target); return true; }
}
bool dispatch(weak Check checkView, weak Box target) { return checkView?.test(target) ?? false; }
bool virtualCall(weak CheckBase checkView, weak Box target) { return checkView?.test(target) ?? false; }
bool mutate(weak Box arg) { replace(arg); return true; }
bool namedRead(bool flagValue, {weak Box arg}) { return inspect(arg); }
bool forward(weak Box arg) { return inspect(arg); }
bool even(weak Box arg, int64 nValue) {
    if (nValue == 0) { return forward(arg); }
    return odd(arg, nValue - 1);
}
bool odd(weak Box arg, int64 nValue) { return even(arg, nValue - 1); }
void changeOther(weak Box arg) { arg?.other.close(); }
void invoke(Reader readValue, weak Box arg) { readValue(arg); }
void escape(weak Box arg) {
    own Action actionOwner = () { replace(arg); };
    actionOwner();
}
bool inspect(weak Box boxView) { return boxView?.r.isOpen(); }
void replace(weak Box boxView) { unsafe { boxView?.r = transfer fresh(); } }
NativeResource<release> fresh() { unsafe {
    own NativeResource valueOwner = new NativeResource(acquire(), release);
    return transfer valueOwner;
} }
void exercise(bool flagValue) { unsafe {
    own NativeResource rOwner = new NativeResource(acquire(), release);
    own NativeResource emptyOwner = new NativeResource(null, release);
    own Box aOwner = new Box();
    own Box bOwner = new Box();
'''
END = '\n} }\nvoid main() { exercise(true); }\n'
CLOSED = "NativeResource 'rOwner' is closed"
MOVED = "NativeResource 'rOwner' was transferred"
FIELD = "NativeResource 'aOwner.r' is closed"

REJECT = [
    ("outer: while (true) { while (true) { try { break outer; } finally { rOwner.close(); } } "
     "refill(rOwner); } read_byte(rOwner);", CLOSED),
    ("outer: while (rOwner.isOpen()) { while (true) { rOwner.close(); continue outer; } } "
     "read_byte(rOwner);", CLOSED),
    ("aOwner.r = transfer rOwner; aOwner.r = transfer aOwner.r;", "cannot transfer a NativeResource to itself"),
    ("refill_pair(aOwner.r, aOwner.r);", "owned output owner cannot appear more than once"),
    ("mix(aOwner.r, aOwner.r);", "owned output owner cannot appear more than once"),
    ("swap_mix(aOwner.r, aOwner.r);", "owned output owner cannot appear more than once"),
    ("aOwner.r = transfer rOwner; take_with_read(transfer aOwner.r, aOwner.r, true);",
     "native transfer owner cannot also be passed"),
    ("own NativeResource constOwner = new NativeResource(acquire_const(), release_const); constOwner.waitReady(arm, 0);",
     "waitReady requires a mutable NativeResource"),
    ("rOwner.waitReady(bad_arm, 0);", "waitReady requires an extern C int64 adapter"),
    ("own NativeBuffer bufOwner = new NativeBuffer(8); bufOwner.runAsync(bad_worker, 0);",
     "runAsync requires an extern C int64 adapter"),
    ("weak Box arg = &aOwner; print(namedRead(true, arg = arg)); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; own Action job = () { print(forward(aliasView)); }; "
     "Action savedValue = job; savedValue(); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; switch (flagValue) { case true: aliasView = &bOwner; break; default: aliasView = null; } "
     "replace(aliasView); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; aliasView = &bOwner; aliasView?.r.close(); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; aliasView = null; read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; aliasView = &bOwner; print(aliasView?.r.isOpen()); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; print(forward(aliasView)); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; print(even(aliasView, 2)); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; weak Box nextView = aliasView; print(inspect(nextView)); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; own Action job = () { print(aliasView?.r.isOpen()); }; "
     "job(); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; own Action job = () { print(1); }; job(); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; changeOther(aliasView); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; aliasView?.other = transfer rOwner; read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; if (flagValue) { aliasView = &bOwner; } else { aliasView = null; } "
     "replace(aliasView); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; while (flagValue) { aliasView = &bOwner; replace(aliasView); break; } read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; try { print(1); } finally { aliasView = &bOwner; } replace(aliasView); read_byte(aOwner.r);", FIELD),
    ("Reader fnValue = inspect; weak Box arg = &aOwner; print(fnValue(arg)); read_byte(aOwner.r);", FIELD),
    ("own Query query = new Query(); weak Query queryView = &query; weak Box arg = &aOwner; print(dispatch(queryView, arg)); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &bOwner; aliasView = &aOwner; refill(aOwner.r); bool okValue = aliasView?.r.isOpen(); "
     "aliasView = &bOwner; if (!okValue) { read_byte(aOwner.r); }", FIELD),
    ("weak Box aliasView = &aOwner; aOwner.r.close(); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; print(aliasView != null); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; print(aliasView?.r.isOpen()); read_byte(aOwner.r);", FIELD),
    ("weak Box arg = &aOwner; print(inspect(arg)); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; refill(aOwner.r); if (!aliasView?.r.isOpen()) { read_byte(aOwner.r); }", FIELD),
    ("weak Box aliasView = &aOwner; refill(aOwner.r); bool savedValue = aliasView?.r.isOpen(); "
     "if (!savedValue) { read_byte(aOwner.r); }", FIELD),
    ("weak Box aliasView = &aOwner; aOwner.r = transfer rOwner; emptyOwner = transfer aOwner.r; "
     "print(aliasView?.r.isOpen()); read_byte(aOwner.r);", "'aOwner.r' was transferred"),
    ("weak Box aView = &aOwner; weak Box bView = &bOwner; replace(bView); print(aView?.r.isOpen()); read_byte(aOwner.r);", FIELD),
    ("weak Box aliasView = &aOwner; aOwner.r = transfer rOwner; print(aliasView?.r.isOpen()); refill(aOwner.r);",
     "'aOwner.r' is already open"),
    ("while (true) { while (true) { rOwner.close(); break; } break; } read_byte(rOwner);", CLOSED),
    ("while (true) { try { switch (flagValue) { case true: continue; default: break; } } "
     "finally { rOwner.close(); } break; } read_byte(rOwner);", CLOSED),
    ("try { try { return; } finally { rOwner.close(); throw Failure(); } } "
     "catch { read_byte(rOwner); }", CLOSED),
    ("rOwner = transfer aOwner.r;", FIELD),
    ("aOwner.r = transfer rOwner; emptyOwner = transfer aOwner.r; read_byte(aOwner.r);",
     "'aOwner.r' was transferred"),
    ("aOwner.r = transfer rOwner; emptyOwner = transfer aOwner.r; refill(emptyOwner);",
     "'emptyOwner' is already open"),
    ("rOwner = transfer rOwner;", "cannot transfer a NativeResource to itself"),
    ("rOwner = transfer emptyOwner;", "'emptyOwner' is closed"),
    ("emptyOwner = transfer rOwner; read_byte(rOwner);", MOVED),
    ("emptyOwner = transfer rOwner; refill(emptyOwner);", "'emptyOwner' is already open"),
    ("own NativeResource xOwner = new NativeResource(acquire(), release_status); rOwner = transfer xOwner;",
     "release contracts do not match"),
    ("emptyOwner = rOwner;", "cannot reassign strong owner"),
    ("rOwner.close(); read_byte(rOwner);", CLOSED),
    ("switch (rOwner.isOpen()) { case true: break; default: read_byte(rOwner); }", CLOSED),
    ("print(switch (rOwner.isOpen()) { case false => read_byte(rOwner), default => 1 });", CLOSED),
    ("while (true) { switch (flagValue) { case true: continue; default: rOwner.close(); } break; } read_byte(rOwner);", CLOSED),
    ("own List<int64> l = new List<int64>(); for (int64 iValue in l) { rOwner.close(); read_byte(rOwner); }", CLOSED),
    ("if (-7 == status(transfer rOwner)) { read_byte(rOwner); }", MOVED),
    ("bool okValue = maybe(emptyOwner); if (okValue == false) { read_byte(emptyOwner); }", "'emptyOwner' is closed"),
    ("try { take(transfer rOwner); } finally { rOwner.close(); } read_byte(rOwner);", CLOSED),
    ("rOwner.close(); try { throw Failure(); } catch { read_byte(rOwner); }", CLOSED),
    ("rOwner.close(); rOwner.close(); own NativeView v = new NativeView(rOwner, 0, 1);", CLOSED),
    ("own NativeResource newOwner = new NativeResource(transfer emptyOwner);", "'emptyOwner' is closed"),
    ("own NativeResource newOwner = new NativeResource(transfer rOwner); read_byte(rOwner);", MOVED),
    ("aOwner.r = transfer rOwner; bOwner.r = transfer rOwner;", MOVED),
    ("if (flagValue) { rOwner.close(); } else { return; } read_byte(rOwner);", CLOSED),
    ("if (flagValue) { rOwner.close(); } else { take(transfer rOwner); } read_byte(rOwner);", CLOSED),
    ("switch (flagValue) { case true: rOwner.close(); break; default: rOwner.close(); } read_byte(rOwner);", CLOSED),
    ("while (true) { rOwner.close(); break; } read_byte(rOwner);", CLOSED),
    ("while (rOwner.isOpen()) { rOwner.close(); continue; } read_byte(rOwner);", CLOSED),
    ("while (true) { try { break; } finally { rOwner.close(); } } read_byte(rOwner);", CLOSED),
    ("try { rOwner.close(); throw Failure(); } catch { read_byte(rOwner); }", CLOSED),
    ("try { print(1); } finally { rOwner.close(); } read_byte(rOwner);", CLOSED),
    ("try { try { throw Failure(); } finally { rOwner.close(); } } catch { read_byte(rOwner); }", CLOSED),
    ("if (rOwner.isOpen()) { return; } read_byte(rOwner);", CLOSED),
    ("if (!rOwner.isOpen() && read_byte(rOwner) == 1) { print(1); }", CLOSED),
    ("if (!!rOwner.isOpen()) { return; } read_byte(rOwner);", CLOSED),
    ("if (rOwner.isOpen() == false && read_byte(rOwner) == 1) { print(1); }", CLOSED),
    ("if (rOwner.isOpen() || read_byte(rOwner) == 1) { print(1); }", CLOSED),
    ("bool openValue = rOwner.isOpen(); if (openValue == false) { read_byte(rOwner); }", CLOSED),
    ("if (rOwner.isOpen()) { refill(rOwner); }", "'rOwner' is already open"),
    ("take(transfer rOwner); read_byte(rOwner);", MOVED),
    ("if (consume(transfer rOwner, flagValue)) { read_byte(rOwner); }", MOVED),
    ("bool taken = consume(transfer rOwner, flagValue); if (taken) { read_byte(rOwner); }", MOVED),
    ("if (status(transfer rOwner) == -7) { read_byte(rOwner); }", MOVED),
    ("int64 codeValue = status(transfer rOwner); if (codeValue != -7) { return; } read_byte(rOwner);", MOVED),
    ("if (pointer(transfer rOwner) != null) { read_byte(rOwner); }", MOVED),
    ("if (maybe(emptyOwner) == false) { read_byte(emptyOwner); }", "'emptyOwner' is closed"),
    ("read_byte(aOwner.r);", FIELD),
    ("aOwner.r = transfer rOwner; aOwner.r.close(); read_byte(aOwner.r);", FIELD),
    ("aOwner.r = transfer rOwner; bOwner.r = transfer aOwner.r; read_byte(aOwner.r);",
     "'aOwner.r' was transferred"),
    ("if (aOwner.r.isOpen() == false) { read_byte(aOwner.r); }", FIELD),
    ("aOwner.r = transfer rOwner; refill(aOwner.r);", "'aOwner.r' is already open"),
]

ACCEPT = [
    "outer: while (true) { while (true) { break outer; } rOwner.close(); } read_byte(rOwner);",
    "refill_pair(aOwner.r, bOwner.r);",
    "refill_pair(aOwner.r, aOwner.other);",
    "aOwner.r = transfer rOwner; bOwner.r = transfer aOwner.r;",
    "rOwner.waitReady(arm, 0);",
    "Reader readValue = inspect; if (flagValue) { readValue = mutate; } weak Box arg = &aOwner; print(readValue(arg)); read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; own Action mutate = () { replace(aliasView); }; "
    "Action savedValue = mutate; savedValue(); read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; aliasView?.other = transfer rOwner; read_byte(aOwner.other);",
    "weak Box aliasView = &aOwner; if (flagValue) { aliasView = &bOwner; } replace(aliasView); read_byte(aOwner.r);",
    "weak Box aliasView = &bOwner; while (flagValue) { replace(aliasView); aliasView = &aOwner; } read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; try { print(1); aliasView = &bOwner; } catch { replace(aliasView); } read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; own Action job = () { replace(aliasView); }; job(); read_byte(aOwner.r);",
    "weak Box arg = &aOwner; escape(arg); read_byte(aOwner.r);",
    "own Update update = new Update(); weak Update updateView = &update; weak Box arg = &aOwner; print(virtualCall(updateView, arg)); read_byte(aOwner.r);",
    "weak Box arg = &aOwner; invoke(inspect, arg); read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; if (flagValue) { aliasView = &bOwner; } refill(aOwner.r); "
    "if (!aliasView?.r.isOpen()) { read_byte(aOwner.r); }",
    "if (flagValue) { rOwner.close(); throw Failure(); } read_byte(rOwner);",
    "while (flagValue) { while (true) { rOwner.close(); break; } continue; } read_byte(rOwner);",
    "try { throw Failure(); } catch { rOwner.close(); return; } read_byte(rOwner);",
    "aOwner.r = transfer rOwner; rOwner = transfer aOwner.r; refill(aOwner.r); read_byte(rOwner);",
    "emptyOwner = transfer rOwner; rOwner = transfer emptyOwner; read_byte(rOwner);",
    "rOwner.close(); rOwner.close(); print(rOwner.isOpen()); refill(rOwner); read_byte(rOwner);",
    "take(transfer rOwner); refill(rOwner); read_byte(rOwner);",
    "if (flagValue) { rOwner.close(); } read_byte(rOwner);",
    "try { if (flagValue) { rOwner.close(); return; } } finally { read_byte(rOwner); }",
    "rOwner.close(); while (flagValue) { refill(rOwner); break; } read_byte(rOwner);",
    "if (rOwner.isOpen() == false) { refill(rOwner); } read_byte(rOwner);",
    "if (consume(transfer rOwner, flagValue)) { refill(rOwner); } read_byte(rOwner);",
    "while (flagValue) { rOwner.close(); break; } read_byte(rOwner);",
    "while (flagValue) { if (rOwner.isOpen()) { read_byte(rOwner); } rOwner.close(); }",
    "try { if (flagValue) { rOwner.close(); return; } } finally { print(rOwner.isOpen()); } read_byte(rOwner);",
    "try { aOwner.r = transfer rOwner; } catch { read_byte(rOwner); }",
    "if (!rOwner.isOpen() || read_byte(rOwner) == 1) { print(1); }",
    "if (rOwner.isOpen() && read_byte(rOwner) == 1) { print(1); }",
    "consume(transfer rOwner, flagValue); read_byte(rOwner);",
    "bool taken = consume(transfer rOwner, flagValue); taken = true; if (taken) { read_byte(rOwner); }",
    "bool taken = consume(transfer rOwner, flagValue); change(taken); if (taken) { read_byte(rOwner); }",
    "bool taken = consume(transfer rOwner, flagValue); rOwner.close(); refill(rOwner); if (taken) { read_byte(rOwner); }",
    "aOwner.r = transfer rOwner; bOwner.r.close(); read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; aOwner.r.close(); aliasView?.r = transfer rOwner; read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; try { print(1); } finally { aliasView?.r = transfer rOwner; } read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; if (flagValue) { replace(aliasView); } read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; weak Box moreView = aliasView; replace(moreView); read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; print(aliasView?.r.isOpen()); replace(aliasView); read_byte(aOwner.r);",
    "weak Box aliasView = &aOwner; bool oldValue = aliasView?.r.isOpen(); aOwner.r = transfer rOwner; "
    "if (!oldValue) { read_byte(aOwner.r); }",
    "weak Box aliasView = &aOwner; refill(aOwner.r); if (aliasView?.r.isOpen()) { read_byte(aOwner.r); }",
    "refill(aOwner.r); if (aOwner.r.isOpen()) { read_byte(aOwner.r); }",
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-resource-flow-") as directory:
        root = Path(directory)
        source, header = root / "case.meo", root / "api.h"
        header.write_text(HEADER + """
void take(uint8_t *);
int status(uint8_t *);
void *pointer(uint8_t *);
_Bool maybe(uint8_t **);
void change(_Bool *);
int64_t *bad_worker(uint8_t *, int64_t);
const int64_t *bad_arm(uint8_t *, uint64_t);
int64_t arm(uint8_t *, uint64_t);
void mix(const uint8_t *, uint8_t **);
void swap_mix(uint8_t **, const uint8_t *);
""")
        for index, (body, diagnostic) in enumerate(REJECT + [(case, None) for case in ACCEPT]):
            output = root / f"case-{index}.c"
            source.write_text(API + body + END)
            status, text = run_command([args.compiler.resolve(), "--emit-c", "--c-header",
                                        header, source, output], root)
            if diagnostic:
                if status != 1 or output.exists() or diagnostic not in text or f":{API.count(chr(10)) + 1}:" not in text:
                    raise RuntimeError(f"{body}\nExpected {diagnostic}, got {status}: {text}")
            elif status or not output.is_file():
                raise RuntimeError(f"{body}\nUnexpected rejection: {text}")
            elif "read_byte(" in body and " = meo_native_resource_borrow(" not in output.read_text():
                raise RuntimeError(f"missing runtime check: {body}")
        # A private release declared again in an importing module still
        # addresses the same C entry point. Never call it as a borrow.
        for module in ("app", "provider"):
            (root / module).mkdir()
        (root / "provider/api.meo").write_text(
            'module provider; extern "C" void release(c_inout uint8 p); '
            'public class Box { embed NativeResource<release> r; }')
        app = root / "app/main.meo"
        app.write_text('module app; import provider; extern "C" void release(c_inout uint8 p); '
                       'extern "C" void refill(c_owned_out uint8 p); void main() { unsafe { '
                       'own provider.Box boxOwner = new provider.Box(); refill(boxOwner.r); release(boxOwner.r); } }')
        output.write_text("preserve")
        status, text = run_command([args.compiler.resolve(), "--emit-c", "--c-header",
                                    header, app, output], root)
        if status != 1 or "release function cannot borrow" not in text or output.read_text() != "preserve":
            raise RuntimeError(f"cross-module release protection failed: {status} {text}")
    print("PASS cross-module release protection and output preservation")
    print(f"PASS resource flow: {len(REJECT)} diagnostics, {len(ACCEPT)} accepted cases")


if __name__ == "__main__":
    main()
