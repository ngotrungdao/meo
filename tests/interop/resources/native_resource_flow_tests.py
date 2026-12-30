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
extern "C" void take(c_take_always uint8 v_p);
extern "C" c_int status(c_take_if_eq(-7) uint8 v_p);
extern "C" NativePtr pointer(c_take_if_nonnull uint8 v_p);
extern "C" bool maybe(c_owned_out_if_true uint8 v_p);
extern "C" void change(c_inout bool v_flag);
extern "C" c_ptr int64 bad_worker(c_inout uint8 v_bytes, int64 v_size);
extern "C" const c_ptr int64 bad_arm(c_inout uint8 v_state, uint64 v_id);
extern "C" int64 arm(c_inout uint8 v_state, uint64 v_id);
extern "C" void mix(c_in uint8 v_input, c_owned_out uint8 v_slot);
extern "C" void swap_mix(c_owned_out uint8 v_slot, c_in uint8 v_input);
exception Failure {}
alias Action = void Function();
alias Reader = bool Function(weak Box);
class Box { NativeResource<release> e_r; NativeResource<release> e_other; }
interface Check { bool test(Box w_target); }
class Query implements Check {
    bool test(Box w_target) { return inspect(w_target); }
}
class CheckBase { virtual bool test(Box w_target) { return inspect(w_target); } }
class Update extends CheckBase {
    override bool test(Box w_target) { replace(w_target); return true; }
}
bool dispatch(Check w_check, Box w_target) { return w_check?.test(w_target) ?? false; }
bool virtualCall(CheckBase w_check, Box w_target) { return w_check?.test(w_target) ?? false; }
bool mutate(Box w_arg) { replace(w_arg); return true; }
bool namedRead(bool v_flag, {Box w_arg}) { return inspect(w_arg); }
bool forward(Box w_arg) { return inspect(w_arg); }
bool even(Box w_arg, int64 v_n) {
    if (v_n == 0) { return forward(w_arg); }
    return odd(w_arg, v_n - 1);
}
bool odd(Box w_arg, int64 v_n) { return even(w_arg, v_n - 1); }
void changeOther(Box w_arg) { w_arg?.e_other.close(); }
void invoke(Reader v_read, Box w_arg) { v_read(w_arg); }
void escape(Box w_arg) {
    Action s_action = () { replace(w_arg); };
    s_action();
}
bool inspect(Box w_box) { return w_box?.e_r.isOpen(); }
void replace(Box w_box) { unsafe { w_box?.e_r = transfer fresh(); } }
NativeResource<release> fresh() { unsafe {
    NativeResource s_value = new NativeResource(acquire(), release);
    return transfer s_value;
} }
void exercise(bool v_flag) { unsafe {
    NativeResource s_r = new NativeResource(acquire(), release);
    NativeResource s_empty = new NativeResource(null, release);
    Box s_a = new Box();
    Box s_b = new Box();
'''
END = '\n} }\nvoid main() { exercise(true); }\n'
CLOSED = "NativeResource 's_r' is closed"
MOVED = "NativeResource 's_r' was transferred"
FIELD = "NativeResource 's_a.e_r' is closed"

REJECT = [
    ("outer: while (true) { while (true) { try { break outer; } finally { s_r.close(); } } "
     "refill(s_r); } read_byte(s_r);", CLOSED),
    ("outer: while (s_r.isOpen()) { while (true) { s_r.close(); continue outer; } } "
     "read_byte(s_r);", CLOSED),
    ("s_a.e_r = transfer s_r; s_a.e_r = transfer s_a.e_r;", "cannot transfer a NativeResource to itself"),
    ("refill_pair(s_a.e_r, s_a.e_r);", "owned output owner cannot appear more than once"),
    ("mix(s_a.e_r, s_a.e_r);", "owned output owner cannot appear more than once"),
    ("swap_mix(s_a.e_r, s_a.e_r);", "owned output owner cannot appear more than once"),
    ("s_a.e_r = transfer s_r; take_with_read(transfer s_a.e_r, s_a.e_r, true);",
     "native transfer owner cannot also be passed"),
    ("NativeResource s_const = new NativeResource(acquire_const(), release_const); s_const.waitReady(arm, 0);",
     "waitReady requires a mutable NativeResource"),
    ("s_r.waitReady(bad_arm, 0);", "waitReady requires an extern C int64 adapter"),
    ("NativeBuffer s_buf = new NativeBuffer(8); s_buf.runAsync(bad_worker, 0);",
     "runAsync requires an extern C int64 adapter"),
    ("Box w_arg = s_a; print(namedRead(true, w_arg = w_arg)); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; Action s_job = () { print(forward(w_alias)); }; "
     "Action v_saved = s_job; v_saved(); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; switch (v_flag) { case true: w_alias = s_b; break; default: w_alias = null; } "
     "replace(w_alias); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; w_alias = s_b; w_alias?.e_r.close(); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; w_alias = null; read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; w_alias = s_b; print(w_alias?.e_r.isOpen()); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; print(forward(w_alias)); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; print(even(w_alias, 2)); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; Box w_next = w_alias; print(inspect(w_next)); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; Action s_job = () { print(w_alias?.e_r.isOpen()); }; "
     "s_job(); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; Action s_job = () { print(1); }; s_job(); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; changeOther(w_alias); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; w_alias?.e_other = transfer s_r; read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; if (v_flag) { w_alias = s_b; } else { w_alias = null; } "
     "replace(w_alias); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; while (v_flag) { w_alias = s_b; replace(w_alias); break; } read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; try { print(1); } finally { w_alias = s_b; } replace(w_alias); read_byte(s_a.e_r);", FIELD),
    ("Reader v_fn = inspect; Box w_arg = s_a; print(v_fn(w_arg)); read_byte(s_a.e_r);", FIELD),
    ("Query s_query = new Query(); Query w_query = s_query; Box w_arg = s_a; print(dispatch(w_query, w_arg)); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_b; w_alias = s_a; refill(s_a.e_r); bool v_ok = w_alias?.e_r.isOpen(); "
     "w_alias = s_b; if (!v_ok) { read_byte(s_a.e_r); }", FIELD),
    ("Box w_alias = s_a; s_a.e_r.close(); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; print(w_alias != null); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; print(w_alias?.e_r.isOpen()); read_byte(s_a.e_r);", FIELD),
    ("Box w_arg = s_a; print(inspect(w_arg)); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; refill(s_a.e_r); if (!w_alias?.e_r.isOpen()) { read_byte(s_a.e_r); }", FIELD),
    ("Box w_alias = s_a; refill(s_a.e_r); bool v_saved = w_alias?.e_r.isOpen(); "
     "if (!v_saved) { read_byte(s_a.e_r); }", FIELD),
    ("Box w_alias = s_a; s_a.e_r = transfer s_r; s_empty = transfer s_a.e_r; "
     "print(w_alias?.e_r.isOpen()); read_byte(s_a.e_r);", "'s_a.e_r' was transferred"),
    ("Box w_a = s_a; Box w_b = s_b; replace(w_b); print(w_a?.e_r.isOpen()); read_byte(s_a.e_r);", FIELD),
    ("Box w_alias = s_a; s_a.e_r = transfer s_r; print(w_alias?.e_r.isOpen()); refill(s_a.e_r);",
     "'s_a.e_r' is already open"),
    ("while (true) { while (true) { s_r.close(); break; } break; } read_byte(s_r);", CLOSED),
    ("while (true) { try { switch (v_flag) { case true: continue; default: break; } } "
     "finally { s_r.close(); } break; } read_byte(s_r);", CLOSED),
    ("try { try { return; } finally { s_r.close(); throw Failure(); } } "
     "catch { read_byte(s_r); }", CLOSED),
    ("s_r = transfer s_a.e_r;", FIELD),
    ("s_a.e_r = transfer s_r; s_empty = transfer s_a.e_r; read_byte(s_a.e_r);",
     "'s_a.e_r' was transferred"),
    ("s_a.e_r = transfer s_r; s_empty = transfer s_a.e_r; refill(s_empty);",
     "'s_empty' is already open"),
    ("s_r = transfer s_r;", "cannot transfer a NativeResource to itself"),
    ("s_r = transfer s_empty;", "'s_empty' is closed"),
    ("s_empty = transfer s_r; read_byte(s_r);", MOVED),
    ("s_empty = transfer s_r; refill(s_empty);", "'s_empty' is already open"),
    ("NativeResource s_x = new NativeResource(acquire(), release_status); s_r = transfer s_x;",
     "release contracts do not match"),
    ("s_empty = s_r;", "cannot reassign strong owner"),
    ("s_r.close(); read_byte(s_r);", CLOSED),
    ("switch (s_r.isOpen()) { case true: break; default: read_byte(s_r); }", CLOSED),
    ("print(switch (s_r.isOpen()) { case false => read_byte(s_r), default => 1 });", CLOSED),
    ("while (true) { switch (v_flag) { case true: continue; default: s_r.close(); } break; } read_byte(s_r);", CLOSED),
    ("List<int64> s_l = new List<int64>(); for (int64 v_i in s_l) { s_r.close(); read_byte(s_r); }", CLOSED),
    ("if (-7 == status(transfer s_r)) { read_byte(s_r); }", MOVED),
    ("bool v_ok = maybe(s_empty); if (v_ok == false) { read_byte(s_empty); }", "'s_empty' is closed"),
    ("try { take(transfer s_r); } finally { s_r.close(); } read_byte(s_r);", CLOSED),
    ("s_r.close(); try { throw Failure(); } catch { read_byte(s_r); }", CLOSED),
    ("s_r.close(); s_r.close(); NativeView s_v = new NativeView(s_r, 0, 1);", CLOSED),
    ("NativeResource s_new = new NativeResource(transfer s_empty);", "'s_empty' is closed"),
    ("NativeResource s_new = new NativeResource(transfer s_r); read_byte(s_r);", MOVED),
    ("s_a.e_r = transfer s_r; s_b.e_r = transfer s_r;", MOVED),
    ("if (v_flag) { s_r.close(); } else { return; } read_byte(s_r);", CLOSED),
    ("if (v_flag) { s_r.close(); } else { take(transfer s_r); } read_byte(s_r);", CLOSED),
    ("switch (v_flag) { case true: s_r.close(); break; default: s_r.close(); } read_byte(s_r);", CLOSED),
    ("while (true) { s_r.close(); break; } read_byte(s_r);", CLOSED),
    ("while (s_r.isOpen()) { s_r.close(); continue; } read_byte(s_r);", CLOSED),
    ("while (true) { try { break; } finally { s_r.close(); } } read_byte(s_r);", CLOSED),
    ("try { s_r.close(); throw Failure(); } catch { read_byte(s_r); }", CLOSED),
    ("try { print(1); } finally { s_r.close(); } read_byte(s_r);", CLOSED),
    ("try { try { throw Failure(); } finally { s_r.close(); } } catch { read_byte(s_r); }", CLOSED),
    ("if (s_r.isOpen()) { return; } read_byte(s_r);", CLOSED),
    ("if (!s_r.isOpen() && read_byte(s_r) == 1) { print(1); }", CLOSED),
    ("if (!!s_r.isOpen()) { return; } read_byte(s_r);", CLOSED),
    ("if (s_r.isOpen() == false && read_byte(s_r) == 1) { print(1); }", CLOSED),
    ("if (s_r.isOpen() || read_byte(s_r) == 1) { print(1); }", CLOSED),
    ("bool v_open = s_r.isOpen(); if (v_open == false) { read_byte(s_r); }", CLOSED),
    ("if (s_r.isOpen()) { refill(s_r); }", "'s_r' is already open"),
    ("take(transfer s_r); read_byte(s_r);", MOVED),
    ("if (consume(transfer s_r, v_flag)) { read_byte(s_r); }", MOVED),
    ("bool v_taken = consume(transfer s_r, v_flag); if (v_taken) { read_byte(s_r); }", MOVED),
    ("if (status(transfer s_r) == -7) { read_byte(s_r); }", MOVED),
    ("int64 v_code = status(transfer s_r); if (v_code != -7) { return; } read_byte(s_r);", MOVED),
    ("if (pointer(transfer s_r) != null) { read_byte(s_r); }", MOVED),
    ("if (maybe(s_empty) == false) { read_byte(s_empty); }", "'s_empty' is closed"),
    ("read_byte(s_a.e_r);", FIELD),
    ("s_a.e_r = transfer s_r; s_a.e_r.close(); read_byte(s_a.e_r);", FIELD),
    ("s_a.e_r = transfer s_r; s_b.e_r = transfer s_a.e_r; read_byte(s_a.e_r);",
     "'s_a.e_r' was transferred"),
    ("if (s_a.e_r.isOpen() == false) { read_byte(s_a.e_r); }", FIELD),
    ("s_a.e_r = transfer s_r; refill(s_a.e_r);", "'s_a.e_r' is already open"),
]

ACCEPT = [
    "outer: while (true) { while (true) { break outer; } s_r.close(); } read_byte(s_r);",
    "refill_pair(s_a.e_r, s_b.e_r);",
    "refill_pair(s_a.e_r, s_a.e_other);",
    "s_a.e_r = transfer s_r; s_b.e_r = transfer s_a.e_r;",
    "s_r.waitReady(arm, 0);",
    "Reader v_read = inspect; if (v_flag) { v_read = mutate; } Box w_arg = s_a; print(v_read(w_arg)); read_byte(s_a.e_r);",
    "Box w_alias = s_a; Action s_mutate = () { replace(w_alias); }; "
    "Action v_saved = s_mutate; v_saved(); read_byte(s_a.e_r);",
    "Box w_alias = s_a; w_alias?.e_other = transfer s_r; read_byte(s_a.e_other);",
    "Box w_alias = s_a; if (v_flag) { w_alias = s_b; } replace(w_alias); read_byte(s_a.e_r);",
    "Box w_alias = s_b; while (v_flag) { replace(w_alias); w_alias = s_a; } read_byte(s_a.e_r);",
    "Box w_alias = s_a; try { print(1); w_alias = s_b; } catch { replace(w_alias); } read_byte(s_a.e_r);",
    "Box w_alias = s_a; Action s_job = () { replace(w_alias); }; s_job(); read_byte(s_a.e_r);",
    "Box w_arg = s_a; escape(w_arg); read_byte(s_a.e_r);",
    "Update s_update = new Update(); Update w_update = s_update; Box w_arg = s_a; print(virtualCall(w_update, w_arg)); read_byte(s_a.e_r);",
    "Box w_arg = s_a; invoke(inspect, w_arg); read_byte(s_a.e_r);",
    "Box w_alias = s_a; if (v_flag) { w_alias = s_b; } refill(s_a.e_r); "
    "if (!w_alias?.e_r.isOpen()) { read_byte(s_a.e_r); }",
    "if (v_flag) { s_r.close(); throw Failure(); } read_byte(s_r);",
    "while (v_flag) { while (true) { s_r.close(); break; } continue; } read_byte(s_r);",
    "try { throw Failure(); } catch { s_r.close(); return; } read_byte(s_r);",
    "s_a.e_r = transfer s_r; s_r = transfer s_a.e_r; refill(s_a.e_r); read_byte(s_r);",
    "s_empty = transfer s_r; s_r = transfer s_empty; read_byte(s_r);",
    "s_r.close(); s_r.close(); print(s_r.isOpen()); refill(s_r); read_byte(s_r);",
    "take(transfer s_r); refill(s_r); read_byte(s_r);",
    "if (v_flag) { s_r.close(); } read_byte(s_r);",
    "try { if (v_flag) { s_r.close(); return; } } finally { read_byte(s_r); }",
    "s_r.close(); while (v_flag) { refill(s_r); break; } read_byte(s_r);",
    "if (s_r.isOpen() == false) { refill(s_r); } read_byte(s_r);",
    "if (consume(transfer s_r, v_flag)) { refill(s_r); } read_byte(s_r);",
    "while (v_flag) { s_r.close(); break; } read_byte(s_r);",
    "while (v_flag) { if (s_r.isOpen()) { read_byte(s_r); } s_r.close(); }",
    "try { if (v_flag) { s_r.close(); return; } } finally { print(s_r.isOpen()); } read_byte(s_r);",
    "try { s_a.e_r = transfer s_r; } catch { read_byte(s_r); }",
    "if (!s_r.isOpen() || read_byte(s_r) == 1) { print(1); }",
    "if (s_r.isOpen() && read_byte(s_r) == 1) { print(1); }",
    "consume(transfer s_r, v_flag); read_byte(s_r);",
    "bool v_taken = consume(transfer s_r, v_flag); v_taken = true; if (v_taken) { read_byte(s_r); }",
    "bool v_taken = consume(transfer s_r, v_flag); change(v_taken); if (v_taken) { read_byte(s_r); }",
    "bool v_taken = consume(transfer s_r, v_flag); s_r.close(); refill(s_r); if (v_taken) { read_byte(s_r); }",
    "s_a.e_r = transfer s_r; s_b.e_r.close(); read_byte(s_a.e_r);",
    "Box w_alias = s_a; s_a.e_r.close(); w_alias?.e_r = transfer s_r; read_byte(s_a.e_r);",
    "Box w_alias = s_a; try { print(1); } finally { w_alias?.e_r = transfer s_r; } read_byte(s_a.e_r);",
    "Box w_alias = s_a; if (v_flag) { replace(w_alias); } read_byte(s_a.e_r);",
    "Box w_alias = s_a; Box w_more = w_alias; replace(w_more); read_byte(s_a.e_r);",
    "Box w_alias = s_a; print(w_alias?.e_r.isOpen()); replace(w_alias); read_byte(s_a.e_r);",
    "Box w_alias = s_a; bool v_old = w_alias?.e_r.isOpen(); s_a.e_r = transfer s_r; "
    "if (!v_old) { read_byte(s_a.e_r); }",
    "Box w_alias = s_a; refill(s_a.e_r); if (w_alias?.e_r.isOpen()) { read_byte(s_a.e_r); }",
    "refill(s_a.e_r); if (s_a.e_r.isOpen()) { read_byte(s_a.e_r); }",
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
            'module provider; extern "C" void release(c_inout uint8 v_p); '
            'public class Box { NativeResource<release> e_r; }')
        app = root / "app/main.meo"
        app.write_text('module app; import provider; extern "C" void release(c_inout uint8 v_p); '
                       'extern "C" void refill(c_owned_out uint8 v_p); void main() { unsafe { '
                       'provider.Box s_box = new provider.Box(); refill(s_box.e_r); release(s_box.e_r); } }')
        output.write_text("preserve")
        status, text = run_command([args.compiler.resolve(), "--emit-c", "--c-header",
                                    header, app, output], root)
        if status != 1 or "release function cannot borrow" not in text or output.read_text() != "preserve":
            raise RuntimeError(f"cross-module release protection failed: {status} {text}")
    print("PASS cross-module release protection and output preservation")
    print(f"PASS resource flow: {len(REJECT)} diagnostics, {len(ACCEPT)} accepted cases")


if __name__ == "__main__":
    main()
