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
extern "C" struct Plain { int64 numberValue as "number"; }
extern "C" struct Address { NativePtr ptr as "ptr"; }
extern "C" struct ReadOnly { NativeConstPtr ptr as "ptr"; }
extern "C" struct Words { cstring ptr as "ptr"; }
extern "C" struct Nested { Address addressValue as "address"; }
extern "C" struct Wrapper { Nested innerValue as "inner"; }
extern "C" struct Envelope { Plain dataValue as "data"; }
void check<T : message>() {}
T identity<T : value>(T argValue) { return argValue; }
T plain<T : unmanaged>(T argValue) { return argValue; }
class Slot<T : unmanaged> { T dataValue; }
class Box<T : value> { T dataValue; }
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
            reject(f"{record} xValue; identity<{record}>(xValue);", pointers)
            reject(f"{record} xValue; plain(xValue);", pointers)
            reject(f"Slot<{record}> slotOwner = new Slot<{record}>();", pointers)
            reject(f"Box<{record}> boxOwner = new Box<{record}>();", pointers)
        for record in ("Plain", "Envelope", "Envelope?"):
            reject(f"check<{record}>();", "channel messages require values")
        for record in ("Plain", "Envelope", "Envelope?", "Address"):
            reject(f"Isolate<{record}> i = isolate {{ {record} xValue; return xValue; }};",
                   "isolate result must be a plain value or string")
            reject(f"{record} xValue; Isolate<void> i = isolate {{ {record} copyValue = xValue; }};",
                   "isolate capture 'xValue' must be a plain value or string")
            reject(f"Channel<{record}> cOwner = new Channel<{record}>(1, 64);",
                   "channel messages require values without references, handles or endpoints")

        # Pointer-free C records remain ordinary local values, including
        # inside a same-isolate task. Keep direct native record copies legal.
        source.write_text(DECL + """
alias Read = int64 Function();
void main() {
    Address addressValue;
    Address copyValue = addressValue;
    print(copyValue.ptr == null);
    Plain xValue;
    xValue.numberValue = 42;
    own Slot<Plain> slotOwner = new Slot<Plain>();
    own Box<Envelope> boxOwner = new Box<Envelope>();
    boxOwner.dataValue = Envelope(identity<Plain>(xValue));
    slotOwner.dataValue = boxOwner.dataValue.dataValue;
    Envelope envValue = Envelope(xValue);
    own Read readOwner = () { return envValue.dataValue.numberValue; };
    own Task<Plain> task = async { return plain(envValue.dataValue); };
    print(readOwner());
    Plain yValue = await task;
    print(yValue.numberValue);
    print(slotOwner.dataValue.numberValue);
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
