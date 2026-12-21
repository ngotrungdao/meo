#!/usr/bin/env python3
"""Static resource diagnostics, unknown states and retained runtime checks."""
import argparse
from pathlib import Path
import tempfile

from native_owner_returns_tests import DECL, HEADER
from test_support import run_command

API = DECL + '''
extern "C" void take(c_take_always uint8 v_p);
extern "C" c_int status(c_take_if_eq(-7) uint8 v_p);
extern "C" NativePtr pointer(c_take_if_nonnull uint8 v_p);
extern "C" bool maybe(c_owned_out_if_true uint8 v_p);
extern "C" void change(c_inout bool v_flag);
exception Failure {}
class Box { NativeResource<release> e_r; }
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
    "Box w_alias = s_a; s_a.e_r.close(); read_byte(s_a.e_r);",
    "refill(s_a.e_r); if (s_a.e_r.isOpen()) { read_byte(s_a.e_r); }",
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="vo4-resource-flow-") as directory:
        root = Path(directory)
        source, header = root / "case.vo4", root / "api.h"
        header.write_text(HEADER + """
void take(uint8_t *);
int status(uint8_t *);
void *pointer(uint8_t *);
_Bool maybe(uint8_t **);
void change(_Bool *);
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
            elif "read_byte(" in body and " = vo_native_resource_borrow(" not in output.read_text():
                raise RuntimeError(f"missing runtime check: {body}")
    print(f"PASS resource flow: {len(REJECT)} diagnostics, {len(ACCEPT)} accepted cases")


if __name__ == "__main__":
    main()
