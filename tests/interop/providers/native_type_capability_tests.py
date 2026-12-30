"""Check record eligibility independently of native ABI validation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import tempfile

from tests.support.test_support import build_windows_executable, run_command


HEADER = """#include <stdint.h>
struct Plain { int64_t number; };
struct Address { void *ptr; };
struct ReadOnly { const void *ptr; };
struct Words { const char *ptr; };
struct Nested { struct Address address; };
struct Wrapper { struct Nested inner; };
struct Envelope { struct Plain data; };
"""
DECL = "import std.console { print }; " + """
extern "C" struct Plain { int64 v_number as "number"; }
extern "C" struct Address { NativePtr v_ptr as "ptr"; }
extern "C" struct ReadOnly { NativeConstPtr v_ptr as "ptr"; }
extern "C" struct Words { cstring v_ptr as "ptr"; }
extern "C" struct Nested { Address v_address as "address"; }
extern "C" struct Wrapper { Nested v_inner as "inner"; }
extern "C" struct Envelope { Plain v_data as "data"; }
void check<T : message>() {}
T identity<T : value>(T v_arg) { return v_arg; }
T plain<T : unmanaged>(T v_arg) { return v_arg; }
class Slot<T : unmanaged> { T v_data; }
class Box<T : value> { T v_data; }
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-record-types-") as directory:
        root = Path(directory)
        header, source, output = root / "api.h", root / "program.meo", root / "program.c"
        header.write_text(HEADER)
        command = [compiler, "--emit-c", "--c-header", header, source, output]

        def reject(body, expected):
            source.write_text(DECL + "void main() { " + body + " }")
            status, text = run_command(command, root)
            if status != 1 or expected not in text or output.exists():
                raise RuntimeError(f"{body}: expected {expected}, got {status}\n{text}")

        pointers = "native pointers cannot be used as generic type arguments"
        for record in ("Address", "ReadOnly", "Words", "Nested", "Wrapper", "Wrapper?"):
            reject(f"{record} v_x; identity<{record}>(v_x);", pointers)
            reject(f"{record} v_x; plain(v_x);", pointers)
            reject(f"Slot<{record}> s_slot = new Slot<{record}>();", pointers)
            reject(f"Box<{record}> s_box = new Box<{record}>();", pointers)
        for record in ("Plain", "Envelope", "Envelope?"):
            reject(f"check<{record}>();", "channel messages require values")
        for record in ("Plain", "Envelope", "Envelope?", "Address"):
            reject(f"Isolate<{record}> s_i = isolate {{ {record} v_x; return v_x; }};",
                   "isolate result must be a plain value or string")
            reject(f"{record} v_x; Isolate<void> s_i = isolate {{ {record} v_copy = v_x; }};",
                   "isolate capture 'v_x' must be a plain value or string")
            reject(f"Channel<{record}> s_c = new Channel<{record}>(1, 64);",
                   "channel messages require values without references, handles or endpoints")

        # Pointer-free C records remain ordinary local values, including
        # inside a same-isolate task. Keep direct native record copies legal.
        source.write_text(DECL + """
alias Read = int64 Function();
void main() {
    Address v_address;
    Address v_copy = v_address;
    print(v_copy.v_ptr == null);
    Plain v_x;
    v_x.v_number = 42;
    Slot<Plain> s_slot = new Slot<Plain>();
    Box<Envelope> s_box = new Box<Envelope>();
    s_box.v_data = Envelope(identity<Plain>(v_x));
    s_slot.v_data = s_box.v_data.v_data;
    Envelope v_env = Envelope(v_x);
    Read s_read = () { return v_env.v_data.v_number; };
    Task<Plain> s_task = async { return plain(v_env.v_data); };
    print(s_read());
    Plain v_y = await s_task;
    print(v_y.v_number);
    print(s_slot.v_data.v_number);
}
""")
        status, text = run_command(command, root)
        if status:
            raise RuntimeError(text)
        executable = root / ("program.exe" if os.name == "nt" else "program")
        if os.name == "nt":
            build_windows_executable(compiler, executable, [output], root, include_dirs=[root])
        else:
            status, text = run_command([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE",
                                        output, "-pthread", "-lm", "-o", executable], root)
            if status:
                raise RuntimeError(text)
        status, text = run_command([executable], root)
        if status or text != "true\n42\n42\n42":
            raise RuntimeError(f"record value compatibility: {status}\n{text}")
        print("PASS native record capability checks")


if __name__ == "__main__":
    main()
