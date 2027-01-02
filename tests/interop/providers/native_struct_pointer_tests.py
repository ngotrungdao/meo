#!/usr/bin/env python3
"""Verify exact void pointer C struct fields and direct aliased storage."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import subprocess
import tempfile

from tests.support.test_support import build_windows_executable


DECLARATIONS = "import std.console { print }; " + """\
extern "C" struct Pointers {
    NativePtr mutable as "mutable_value";
    NativeConstPtr readonly as "readonly_value";
}
extern "C" NativePtr mutable_pointer();
extern "C" NativeConstPtr readonly_pointer();
extern "C" c_int use_mutable(NativePtr pointerValue);
extern "C" c_int use_readonly(NativeConstPtr pointerValue);
extern "C" c_int check(c_in Pointers valueData, bool presentValue);
extern "C" c_int mutate(c_inout Pointers valueData, c_in Pointers aliasValue,
                      c_inout Pointers again);
"""
HEADER = """\
struct Pointers { void *mutable_value; const void *readonly_value; };
void *mutable_pointer(void);
const void *readonly_pointer(void);
int use_mutable(void *);
int use_readonly(const void *);
int check(const struct Pointers *, _Bool);
int mutate(struct Pointers *, const struct Pointers *, struct Pointers *);
"""
PROVIDER = """\
#include "api.h"
static int writable;
static const int readonly = 42;
void *mutable_pointer(void) { return &writable; }
const void *readonly_pointer(void) { return &readonly; }
int use_mutable(void *p) {
    if (p != &writable) return 0;
    *(int *)p = 7;
    return writable == 7;
}
int use_readonly(const void *p) { return p == &readonly; }
int check(const struct Pointers *p, _Bool present) {
    return p->mutable_value == (present ? &writable : 0) &&
           p->readonly_value == (present ? &readonly : 0);
}
int mutate(struct Pointers *p, const struct Pointers *alias, struct Pointers *again) {
    if (p != alias || p != again) return 0;
    if (p->mutable_value) {
        p->mutable_value = 0;
        if (alias->mutable_value) return 0;
        again->readonly_value = 0;
        return check(alias, 0);
    }
    p->mutable_value = &writable;
    if (alias->mutable_value != &writable) return 0;
    again->readonly_value = &readonly;
    return check(alias, 1);
}
"""
BODY = """\
void main() {
    Pointers defaultValue;
    Pointers valueData = Pointers(null, null);
    print(defaultValue.mutable == null);
    print(defaultValue.readonly == null);
    print(valueData.mutable == null);
    print(valueData.readonly == null);
    unsafe {
        print(check(valueData, false));
        NativePtr mutable = mutable_pointer();
        NativeConstPtr readonly = readonly_pointer();
        valueData = Pointers(mutable, readonly);
        print(check(valueData, true));
        print(use_mutable(valueData.mutable));
        print(use_readonly(valueData.readonly));
        NativePtr readValue = valueData.mutable;
        NativeConstPtr const_read = valueData.readonly;
        print(readValue == mutable);
        print(const_read == readonly);
        valueData.mutable = null;
        valueData.readonly = null;
        print(check(valueData, false));
        valueData.mutable = mutable;
        valueData.readonly = readonly;
        print(check(valueData, true));
        print(mutate(valueData, valueData, valueData));
        print(valueData.mutable == null);
        print(valueData.readonly == null);
        print(check(valueData, false));
        print(mutate(valueData, valueData, valueData));
        print(use_mutable(valueData.mutable));
        print(use_readonly(valueData.readonly));
        print(check(valueData, true));
    }
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-native-struct-pointers-") as directory:
        root = Path(directory)
        source, header, generated = root / "program.meo", root / "api.h", root / "program.c"
        provider = root / "provider.c"
        executable = root / ("program.exe" if os.name == "nt" else "program")
        temp = root / "tmp"
        temp.mkdir()
        env = dict(os.environ, TMP=str(temp), TEMP=str(temp), TMPDIR=str(temp))

        def run(*command, success=True, contains=None):
            result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != (0 if success else 1) or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(temp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(temp.iterdir())}")
            return result.stdout.splitlines()

        source.write_text(DECLARATIONS + BODY, encoding="utf-8")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        run(*command)
        # Storage must use the supplied struct, not a generated pointer wrapper.
        emitted = generated.read_text(encoding="utf-8")
        if "struct Pointers" not in emitted:
            raise RuntimeError("native pointer fields lost their header-backed storage")
        if os.name == "nt":
            build_windows_executable(compiler, executable, [generated, provider], root,
                                     include_dirs=[root])
        else:
            run(cc, "-std=c99", "-I", root, "-o", executable, generated, provider, "-lm")
        expected = ["true"] * 4 + ["1"] * 4 + ["true"] * 2 + ["1"] * 3 + ["true"] * 2 + ["1"] * 5
        if run(executable) != expected:
            raise RuntimeError("pointer null/non-null roundtrip, assignment, or repeated alias failed")

        # All have pointer-sized layout; exact pointee qualification/type must
        # still fail validation, in both const directions.
        for invalid in (
            HEADER.replace("void *mutable_value;", "const void *mutable_value;"),
            HEADER.replace("const void *readonly_value;", "void *readonly_value;"),
            HEADER.replace("void *mutable_value;", "int *mutable_value;"),
            HEADER.replace("const void *readonly_value;", "const int *readonly_value;"),
            HEADER.replace("const void *readonly_value;", "volatile void *readonly_value;"),
            HEADER.replace("void *mutable_value;", "void **mutable_value;"),
            HEADER.replace("void *mutable_value; const void *readonly_value;",
                           "const void *readonly_value; void *mutable_value;"),
        ):
            header.write_text(invalid, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, success=False, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("failed pointer field validation replaced output")
        header.write_text(HEADER, encoding="utf-8")

        cases = [
            (DECLARATIONS.replace('NativePtr mutable as', 'NativePtr? mutable as') +
             "void main() {}", "C struct fields cannot be nullable"),
            (DECLARATIONS.replace('NativeConstPtr readonly as', 'NativeConstPtr? readonly as') +
             "void main() {}", "C struct fields cannot be nullable"),
        ]
        for pointer in ("NativePtr", "NativeConstPtr"):
            cases.extend([
                (f"class Ordinary {{ static {pointer} pointerValue; }} void main() {{}}",
                 "native pointer"),
                (f"class Ordinary {{ {pointer} pointerValue; }} void main() {{}}",
                 "native pointers cannot be stored in class fields"),
            ])
        for body in (
            "Pointers valueData = Pointers(null, readonly_pointer()); "
            "NativePtr pointerValue = valueData.readonly;",
            "Pointers valueData = Pointers(null, null); valueData.mutable = readonly_pointer();",
            "Pointers valueData = Pointers(readonly_pointer(), null);",
            "Pointers valueData = Pointers(null, readonly_pointer()); use_mutable(valueData.readonly);",
        ):
            cases.append((DECLARATIONS + "void main() { unsafe { " + body + " } }",
                          "expected NativePtr, got NativeConstPtr"))
        for program, diagnostic in cases:
            source.write_text(program, encoding="utf-8")
            run(*command, success=False, contains=diagnostic)
        print("PASS native struct pointer fields")


if __name__ == "__main__":
    main()
