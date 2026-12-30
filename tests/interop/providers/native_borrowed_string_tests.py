#!/usr/bin/env python3
"""Verify bounded copies of borrowed const C string results."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = TESTS
HEADER = ("#include <stdint.h>\nconst char *get_text(int64_t);\nvoid mutate(void);\n"
          "const void *identity_const(const void *);\nvoid mutate_ptr(void *);\n")
PROVIDER = r"""
#include "api.h"
#include <string.h>
static char storage[16];
const char *get_text(int64_t mode) {
    static const char invalid[] = {(char)0xc0, (char)0x80, 0};
    static const char unterminated[] = {'a', 'b', 'c'};
    if (mode == 0) return 0;
    if (mode == 1) { memcpy(storage, "caf\xc3\xa9", 6); return storage; }
    if (mode == 2) return "a\0ignored";
    if (mode == 3) return "\xf0\x9f\x98\x80";
    if (mode == 4) return invalid;
    if (mode == 5) return unterminated;
    if (mode == 7) return (const char *)(uintptr_t)1;
    if (mode == 8) return "";
    memcpy(storage, "changed", 8); return storage;
}
void mutate(void) { memcpy(storage, "changed", 8); }
const void *identity_const(const void *p) { return p; }
void mutate_ptr(void *p) { (void)p; }
"""
DECLARATIONS = ("import std.console { print }; " 'extern "C" cstring get_text(int64 v_mode); extern "C" void mutate(); '
                'extern "C" NativeConstPtr identity_const(NativeConstPtr v_p); '
                'extern "C" void mutate_ptr(NativePtr v_p); ')
PROGRAM = r"""
module app; import std.native as nt;
""" + DECLARATIONS + r"""
void check(int64 v_mode, int64 v_bound) {
    unsafe {
        try { print(get_text(v_mode).copyUtf8Z(v_bound)); }
        catch (nt.NativeStringError v_error) { print(v_error.v_reason); print(v_error.v_offset); }
    }
}
string generic<T : value>(T v_unused) {
    unsafe { return get_text(3).copyUtf8Z(5); }
}
exception Problem { int64 v_value; }
int64 failingBound() { throw Problem(17); }
NativeConstPtr relay(NativeConstPtr v_pointer) { return v_pointer; }
void main() {
    unsafe {
        NativeConstPtr v_pointer = get_text(1);
        NativeConstPtr v_default;
        print(v_default == null);
        print(identity_const(v_pointer) == relay(v_pointer));
        print(identity_const(null) == null);
        string v_copy = v_pointer.copyUtf8Z(6);
        mutate();
        print(v_copy == "café");
        string v_next = get_text(1).copyUtf8Z(6);
        get_text(6);
        print(v_next == "café");
        print(get_text(0) == null);
        print(get_text(7) != null);
    }
    check(2, 2); check(3, 5); check(8, 1); check(0, 1); check(4, 3);
    check(5, 3); check(1, 0); check(1, -1);
    print(generic(1) == "😀");
    try { unsafe { get_text(1).copyUtf8Z(failingBound()); } }
    catch (Problem v_error) { print(v_error.v_value); }
}
"""
EXPECTED = "true\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue\na\n😀\n\nnull\n-1\nutf8\n0\nunterminated\n3\nbound\n-1\nbound\n-1\ntrue\n17"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-borrowed-string-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, output = app / "main.meo", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, probe = root / "api.o", root / "api.a", root / "probe.exe"

        def require(command):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {text}")
            return text

        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        source.write_text(PROGRAM, encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            require([cc, "-c", "-o", obj, provider])
            require([find_archiver(cc), "rcs", archive, obj])
        require([compiler, "--emit-c", "--c-header", header, source, output])
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "memory/allocations/providers/allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DMEO_RUNTIME_VALIDATE"])
        else:
            require([cc, "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                     FIXTURES / "memory/allocations/providers/allocation_probe.c", archive])
        if require([probe]) != EXPECTED:
            raise RuntimeError("Borrowed string output mismatch")
        seen_string = seen_exception = False
        for failure in range(1, 257):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == EXPECTED:
                break
            if status != 1 or not re.search(r"MEO (string allocation|exception storage|native buffer allocation|object allocation) failed", text):
                raise RuntimeError(f"Allocation failure {failure} leaked or failed incorrectly: {text}")
            seen_string |= "string allocation failed" in text
            seen_exception |= "exception storage failed" in text
        else:
            raise RuntimeError("Allocation failure sweep exceeded its limit")
        if not seen_string or not seen_exception:
            raise RuntimeError("Allocation sweep missed string or exception storage failures")
        direct_provider = archive
        if sys.platform == "darwin":
            direct_provider = root / "libapi.dylib"
            require([cc, "-dynamiclib", "-o", direct_provider, provider])
        require([compiler, "--c-header", header, "--native-lib", direct_provider, source])
        executable = source.with_suffix(".exe" if os.name == "nt" else "")
        if require([executable]) != EXPECTED:
            raise RuntimeError("Borrowed string executable output mismatch")

        for program, error in (
            (DECLARATIONS + "void main() { NativePtr v_p; v_p.copyUtf8Z(2); }", "requires an unsafe block"),
            (DECLARATIONS + "void main() { NativeConstPtr v_p; v_p.copyUtf8Z(2); }", "requires an unsafe block"),
            (DECLARATIONS + "void main() { get_text(1); }", "requires an unsafe block"),
            (DECLARATIONS + "void main() { unsafe { get_text(1).copyUtf8Z(); } }", "expects one positional bound"),
            (DECLARATIONS + 'void main() { unsafe { get_text(1).copyUtf8Z("x"); } }', "expected int64"),
            (DECLARATIONS + "void main() { unsafe { mutate_ptr(get_text(1)); } }", "expected NativePtr, got NativeConstPtr"),
            (DECLARATIONS + "void main() { unsafe { NativePtr v_p = get_text(1); } }", "expected NativePtr, got NativeConstPtr"),
            (DECLARATIONS + "void main() { NativeConstPtr? v_p; }", "NativeConstPtr is already nullable"),
            (DECLARATIONS + "void main() { NativeConstPtr v_p; print(v_p < v_p); }", "cannot compare NativeConstPtr"),
            (DECLARATIONS + "class Holder { NativeConstPtr v_p; } void main() {}", "native pointers cannot be stored in class fields"),
            (DECLARATIONS + "class Holder { static NativeConstPtr v_p; } void main() {}", "native pointer"),
            (DECLARATIONS + "void main() { List<NativeConstPtr> s_p = new List<NativeConstPtr>(); }", "native pointers cannot be stored in collections"),
            (DECLARATIONS + "void main() { Set<NativeConstPtr> s_p = new Set<NativeConstPtr>(); }", "native pointers cannot be stored in collections"),
            (DECLARATIONS + "void main() { Map<string, NativeConstPtr> s_p = new Map<string, NativeConstPtr>(); }", "native pointers cannot be stored in collections"),
            (DECLARATIONS + "void main() { NativeConstPtr v_p; print(v_p[0]); }", "expected a managed object reference"),
            (DECLARATIONS + "void main() { NativeConstPtr v_p; print(*v_p); }", "expected an identifier, got '*'"),
            (DECLARATIONS + "T id<T : value>(T v_p) { return v_p; } void main() { NativeConstPtr v_p; id<NativeConstPtr>(v_p); }", "native pointers cannot be used as generic type arguments"),
            (DECLARATIONS + "T id<T : value>(T v_p) { return v_p; } void main() { NativeConstPtr v_p; id(v_p); }", "generic type arguments must be value types"),
            (DECLARATIONS + "alias Check = bool Function(); void main() { NativeConstPtr v_p = null; Check s_c = () { return v_p == null; }; }", "closure cannot capture native pointer 'v_p'"),
            (DECLARATIONS + 'extern "C" int64 count(cstring v_text); void main() { unsafe { count(get_text(1)); } }', "expected string, got NativeConstPtr"),
        ):
            source.write_text(program, encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or error not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected rejection {error}: {text}")
        source.write_text(DECLARATIONS + "void main() { unsafe { get_text(1); } }", encoding="utf-8")
        for replacement in ("char *get_text", "const void *get_text", "const signed char *get_text"):
            header.write_text(HEADER.replace("const char *get_text", replacement), encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Mismatched C string return {replacement} was not rejected: {text}")
        source.write_text(DECLARATIONS + "void main() { unsafe { identity_const(get_text(1)); } }", encoding="utf-8")
        for replacement in ("void *identity_const(const void *)", "const void *identity_const(void *)"):
            header.write_text(HEADER.replace("const void *identity_const(const void *)", replacement), encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Mismatched const pointer signature {replacement} was not rejected: {text}")
        print(f"PASS borrowed const C strings ({failure - 1} allocation failures)")


if __name__ == "__main__":
    main()
