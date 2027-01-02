#!/usr/bin/env python3
"""Nested by-value C structs, aliasing, layout checks, and fatal cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import ctypes
import os
import re
import subprocess
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive


DECL = "import std.console { print }; " + """\
extern "C" struct CLeaf {
    c_int numberValue as "number"; bool enabled as "enabled";
    char4 scalarValue as "scalar"; NativePtr pointerValue as "pointer";
    NativeConstPtr const_pointer as "const_pointer"; cstring textValue2 as "text";
}
extern "C" struct CBranch { CLeaf leaf as "leaf"; c_size_t countValue as "count"; }
extern "C" struct COuter { CBranch branch as "branch"; c_long serialValue as "serial"; }
extern "C" struct CWideLeaf { c_uintmax_t numberValue as "number"; }
extern "C" struct CWideOuter { CWideLeaf leaf as "leaf"; }
extern "C" void nested_update(c_inout COuter outerValue, c_in COuter aliasValue);
extern "C" c_int nested_read(c_in COuter outerValue);
extern "C" void nested_invalidate(c_inout COuter outerValue);
extern "C" COuter nested_make();
extern "C" COuter nested_roundtrip(COuter valueData);
extern "C" COuter nested_invalid_value();
extern "C" CWideOuter nested_wide_result();
extern "C" c_int nested_optional(c_inout COuter? outerValue, c_in COuter? aliasValue);
extern "C" c_int nested_widen(c_in COuter? outerValue, c_inout COuter aliasValue);
extern "C" c_int nested_widen_reverse(c_in COuter outerValue, c_inout COuter? aliasValue);
extern "C" const c_borrow COuter nested_borrow(c_inout COuter? outerValue, c_int kindValue);
extern "C" c_borrow COuter nested_mutable_borrow(c_inout COuter? outerValue);
extern "C" c_borrow CWideOuter nested_borrow_wide();
extern "C" c_owned COuter nested_factory(c_inout COuter? outerValue);
extern "C" void nested_free(c_inout COuter outerValue);
extern "C" NativePtr open_resource();
extern "C" void release_resource(NativePtr pointerValue);
extern "C" c_int releases();
"""

HEADER = """\
#include <stdint.h>
#include <stddef.h>
struct CLeaf {
    int number; _Bool enabled; uint32_t scalar; void *pointer;
    const void *const_pointer; const char *text;
};
struct CBranch { struct CLeaf leaf; size_t count; };
struct COuter { struct CBranch branch; long serial; };
struct CWideLeaf { uintmax_t number; };
struct CWideOuter { struct CWideLeaf leaf; };
void nested_update(struct COuter *, const struct COuter *);
int nested_read(const struct COuter *);
void nested_invalidate(struct COuter *);
struct COuter nested_make(void);
struct COuter nested_roundtrip(struct COuter);
struct COuter nested_invalid_value(void);
struct CWideOuter nested_wide_result(void);
int nested_optional(struct COuter *, const struct COuter *);
int nested_widen(const struct COuter *, struct COuter *);
int nested_widen_reverse(const struct COuter *, struct COuter *);
const struct COuter *nested_borrow(struct COuter *, int);
struct COuter *nested_mutable_borrow(struct COuter *);
struct CWideOuter *nested_borrow_wide(void);
struct COuter *nested_factory(struct COuter *);
void nested_free(struct COuter *);
void *open_resource(void);
void release_resource(void *);
int releases(void);
"""

PROVIDER = """\
#include "api.h"
#include <stdio.h>
#include <stdlib.h>
static int target, released, live, wide_called;
static void mark(char event) {
    FILE *file = fopen("nested-events", "ab");
    if (!file || fputc(event, file) == EOF || fclose(file)) abort();
}
void *open_resource(void) {
    void *result = malloc(1);
    if (!result) abort();
    ++live;
    return result;
}
void release_resource(void *p) {
    if (p) { --live; ++released; free(p); if (wide_called) mark('c'); }
}
int releases(void) { return released; }
int nested_read(const struct COuter *value) {
    return value->branch.leaf.number + (value->branch.leaf.enabled ? 100 : 0);
}
void nested_update(struct COuter *value, const struct COuter *alias) {
    if (value != alias || value->branch.leaf.number != 7 ||
        !value->branch.leaf.enabled || value->branch.leaf.scalar != 'A' ||
        value->branch.leaf.pointer || value->branch.leaf.const_pointer ||
        value->branch.leaf.text || value->branch.count != 3 || value->serial != 9)
        abort();
    value->branch.leaf.number = 12;
    value->branch.leaf.enabled = 0;
    value->branch.leaf.scalar = UINT32_C(0x1f600);
    value->branch.leaf.pointer = &target;
    value->branch.leaf.const_pointer = &target;
    value->branch.leaf.text = "nested";
    value->branch.count = 4;
    value->serial = 10;
}
void nested_invalidate(struct COuter *value) {
    value->branch.leaf.scalar = UINT32_C(0xd800);
}
struct COuter nested_make(void) {
    struct COuter value = {{{7, 1, 'A', NULL, NULL, NULL}, 3}, 9};
    return value;
}
struct COuter nested_roundtrip(struct COuter value) {
    if (value.branch.leaf.number != 7 || !value.branch.leaf.enabled ||
        value.branch.leaf.scalar != 'A' || value.branch.leaf.pointer ||
        value.branch.leaf.const_pointer || value.branch.leaf.text ||
        value.branch.count != 3 || value.serial != 9) abort();
    value.branch.leaf.number = 42;
    value.branch.leaf.scalar = UINT32_C(0x1f600);
    value.branch.count = 8;
    value.serial = 11;
    return value;
}
struct COuter nested_invalid_value(void) {
    struct COuter value = nested_make();
    value.branch.leaf.scalar = UINT32_C(0xd800);
    return value;
}
struct CWideOuter nested_wide_result(void) {
    struct CWideOuter value = {{1}};
    mark('x');
    wide_called = 1;
    return value;
}
int nested_optional(struct COuter *a, const struct COuter *b) {
    if (a != b) abort();
    if (!a) return 0;
    a->branch.leaf.number = 55;
    return b->branch.leaf.number;
}
int nested_widen(const struct COuter *a, struct COuter *b) {
    if (a != b) abort();
    b->branch.leaf.number = 66;
    return a->branch.leaf.number;
}
int nested_widen_reverse(const struct COuter *a, struct COuter *b) {
    return nested_widen(a, b);
}
struct COuter *nested_mutable_borrow(struct COuter *a) { return a; }
const struct COuter *nested_borrow(struct COuter *a, int kind) {
    static struct COuter invalid;
    if (kind == 3) {
        invalid = nested_make();
        if (a) a->branch.leaf.scalar = UINT32_C(0xd800);
        return &invalid;
    }
    if (kind == 1) return NULL;
    if (kind == 2) {
        invalid = nested_make();
        invalid.branch.leaf.scalar = UINT32_C(0xd800);
        return &invalid;
    }
    if (a) {
        a->branch.leaf.pointer = &target;
        a->branch.leaf.const_pointer = &target;
        a->branch.leaf.text = "borrowed";
    }
    return a;
}
struct CWideOuter *nested_borrow_wide(void) {
    static struct CWideOuter value = {{1}};
    mark('x');
    wide_called = 1;
    return &value;
}
struct COuter *nested_factory(struct COuter *a) {
    struct COuter *result = malloc(sizeof(*result));
    if (!result) abort();
    *result = nested_make();
    if (a) a->branch.leaf.scalar = UINT32_C(0xd800);
    mark('x');
    return result;
}
void nested_free(struct COuter *a) { free(a); mark('c'); }
"""

VALUE = "COuter(CBranch(CLeaf(7, true, 'A', null, null, null), 3), 9)"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    flags = []
    if os.name == "nt":
        cc = compiler.parent / "llvm" / "bin" / "clang.exe"
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={compiler.parent / 'mingw'}",
                 f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                 "-rtlib=libgcc", "-static"]
    with tempfile.TemporaryDirectory(prefix="meo-native-nested-") as directory:
        root = Path(directory)
        temp = root / "temp"
        temp.mkdir()
        env = dict(os.environ, TMP=str(temp), TEMP=str(temp), TMPDIR=str(temp))

        def run(*command, status=0, contains=None, cwd=root):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=env,
                                    capture_output=True, text=True, encoding="utf-8", timeout=180)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(temp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(temp.iterdir())}")
            return result

        header, provider = root / "api.h", root / "provider.c"
        source, generated = root / "program.meo", root / "program.c"
        obj, executable = root / "provider.o", root / ("program.exe" if os.name == "nt" else "program")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        source.write_text(DECL + """\
void main() {
    COuter outerValue = VALUE;
    COuter copyValue = outerValue;
    outerValue.branch.leaf = CLeaf(7, true, 'A', null, null, null);
    outerValue.branch.leaf.numberValue = 7;
    print(copyValue == VALUE);
    print(outerValue == copyValue);
    unsafe {
        print(nested_read(outerValue));
        nested_update(outerValue, outerValue);
    }
    print(outerValue == COuter(CBranch(CLeaf(12, false, '😀',
        outerValue.branch.leaf.pointerValue, outerValue.branch.leaf.const_pointer,
        outerValue.branch.leaf.textValue2), 4), 10));
    print(outerValue.branch.leaf.pointerValue != null);
    print(outerValue.branch.leaf.const_pointer != null);
    print(outerValue.branch.leaf.textValue2 != null);
    unsafe {
        COuter resultValue = nested_make();
        print(resultValue == VALUE);
        COuter roundtrip = nested_roundtrip(resultValue);
        print(resultValue == VALUE);
        print(roundtrip == COuter(CBranch(CLeaf(42, true, '😀', null, null, null), 8), 11));
        COuter? optionalValue = null;
        print(nested_optional(optionalValue, optionalValue));
        optionalValue = VALUE;
        print(nested_optional(optionalValue, optionalValue));
        print((optionalValue ?? VALUE).branch.leaf.numberValue);
        print(nested_widen(resultValue, resultValue));
        print(nested_widen_reverse(resultValue, resultValue));
        COuter? borrowValue = nested_borrow(optionalValue, 0);
        print((borrowValue ?? VALUE).branch.leaf.numberValue);
        print((borrowValue ?? VALUE).branch.leaf.pointerValue != null);
        print((borrowValue ?? VALUE).branch.leaf.const_pointer != null);
        print((borrowValue ?? VALUE).branch.leaf.textValue2 != null);
        optionalValue = null;
        print((borrowValue ?? VALUE).branch.leaf.numberValue);
        print(nested_borrow(null, 1) == null);
        optionalValue = VALUE;
        COuter? orderedValue = nested_borrow(optionalValue, nested_optional(optionalValue, optionalValue));
        print((orderedValue ?? VALUE).branch.leaf.numberValue);
        COuter? mutable_copy = nested_mutable_borrow(optionalValue);
        print((mutable_copy ?? VALUE).branch.leaf.numberValue);
        own NativeResource typed = new NativeResource(nested_factory(null), nested_free);
        COuter? resource_copy = nested_borrow(typed, 0);
        print((resource_copy ?? VALUE).branch.leaf.pointerValue != null);
    }
}
""".replace("VALUE", VALUE), encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        run(cc, *flags, "-std=c99", "-c", provider, "-o", obj)
        run(*command)
        link = [cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                "-o", executable, TESTS / "memory/allocations/providers/allocation_probe.c", obj]
        if os.name != "nt":
            link.append("-lm")
        run(*link)
        expected = ["true", "true", "107", "true", "true", "true", "true",
                    "true", "true", "true", "0", "55", "55", "66", "66", "55",
                    "true", "true", "true", "55", "true", "55", "55", "true"]
        if run(executable).stdout.splitlines() != expected:
            raise RuntimeError("nested native struct construction, mutation, or aliasing failed")
        # The typed-resource factory and release each record one event.
        events = root / "nested-events"
        if events.read_text(encoding="utf-8") != "xc":
            raise RuntimeError("typed struct resource did not release exactly once")
        events.unlink()

        # A pointer result may forward-reference a native struct whose nested
        # by-value fields are defined in order later in the source.
        declaration = 'extern "C" const c_borrow COuter nested_borrow(c_inout COuter? outerValue, c_int kindValue);\n'
        body = DECL.replace(declaration, "")
        import_line = "import std.console { print }; "
        if not body.startswith(import_line):
            raise RuntimeError("nested native struct test lost its import")
        source.write_text(import_line + declaration + body[len(import_line):] +
                          'void main() { unsafe { nested_borrow(null, 1); } }',
                          encoding="utf-8")
        run(*command)
        run(*link)
        run(executable)

        # Force only the generated result helper's width guard. This models an
        # unsupported wider uintmax_t, not an actual wider platform ABI.
        source.write_text(DECL + """\
void main() {
    unsafe {
        own NativeResource ownerData = new NativeResource(open_resource(), release_resource);
        nested_wide_result();
        print("after");
    }
}
""", encoding="utf-8")
        run(*command)
        code = generated.read_text(encoding="utf-8")
        helper = re.search(r"static uint64_t meo_native_uintmax_result\(uintmax_t value\) \{\n.*?\n\}",
                           code, re.DOTALL)
        guard = "if (UINTMAX_MAX > UINT64_MAX)"
        if not helper or helper.group().count(guard) != 1:
            raise RuntimeError("could not locate nested uintmax result width guard")
        code = code.replace(helper.group(), helper.group().replace(guard, "if (1)", 1), 1)
        generated.write_text(code, encoding="utf-8")
        run(*link)
        result = run(executable, status=1, contains="MEO unsupported C integer width for uintmax_t")
        if (result.stdout or result.stderr.strip() != "MEO unsupported C integer width for uintmax_t" or
                not events.exists() or events.read_text(encoding="utf-8") != "xc"):
            raise RuntimeError("nested wide result did not fail after the call and release exactly once")
        events.unlink()

        # A discarded pointer result must validate its complete shallow copy.
        source.write_text(DECL + """\
void main() {
    unsafe {
        own NativeResource ownerData = new NativeResource(open_resource(), release_resource);
        nested_borrow(null, 2);
    }
}
""", encoding="utf-8")
        run(*command)
        run(*link)
        run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("borrowed struct allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected allocation failure {failure}: {text}")
        else:
            raise RuntimeError("borrowed struct allocation sweep exceeded limit")

        source.write_text(DECL + """\
void main() {
    COuter? valueData = VALUE;
    unsafe {
        own NativeResource ownerData = new NativeResource(open_resource(), release_resource);
        nested_borrow(valueData, 3);
    }
}
""".replace("VALUE", VALUE), encoding="utf-8")
        run(*command)
        run(*link)
        run(executable, status=1, contains="MEO invalid Unicode scalar from native function")

        source.write_text(DECL + """\
void main() {
    COuter? valueData = VALUE;
    unsafe { own NativeResource valueOwner = new NativeResource(nested_factory(valueData), nested_free); }
}
""".replace("VALUE", VALUE), encoding="utf-8")
        run(*command)
        run(*link)
        run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        if events.read_text(encoding="utf-8") != "xc":
            raise RuntimeError("factory handle leaked after nullable mutable borrow failed")
        events.unlink()

        source.write_text(DECL + """\
void main() {
    unsafe {
        own NativeResource ownerData = new NativeResource(open_resource(), release_resource);
        nested_borrow_wide();
    }
}
""", encoding="utf-8")
        run(*command)
        code = generated.read_text(encoding="utf-8")
        helper = re.search(r"static uint64_t meo_native_uintmax_result\(uintmax_t value\) \{\n.*?\n\}",
                           code, re.DOTALL)
        if not helper or helper.group().count(guard) != 1:
            raise RuntimeError("could not locate borrowed nested uintmax guard")
        code = code.replace(helper.group(), helper.group().replace(guard, "if (1)", 1), 1)
        generated.write_text(code, encoding="utf-8")
        run(*link)
        run(executable, status=1, contains="MEO unsupported C integer width for uintmax_t")
        if events.read_text(encoding="utf-8") != "xc":
            raise RuntimeError("borrowed wide result did not release its owner")
        events.unlink()

        # A C tag with an identical layout is still not the declared nested type.
        bad_header = HEADER.replace(
            "struct CBranch { struct CLeaf leaf; size_t count; };",
            "struct CLookalike { int number; _Bool enabled; uint32_t scalar; void *pointer; "
            "const void *const_pointer; const char *text; };\n"
            "struct CBranch { struct CLookalike leaf; size_t count; };")
        header.write_text(bad_header, encoding="utf-8")
        generated.write_text("preserved", encoding="utf-8")
        run(*command, status=1, contains="C header signature validation failed")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("wrong nested C tag changed generated output")
        header.write_text(HEADER, encoding="utf-8")

        for invalid in (
            HEADER.replace("const struct COuter *nested_borrow", "struct COuter *nested_borrow"),
            HEADER.replace("struct COuter *nested_mutable_borrow", "const struct COuter *nested_mutable_borrow"),
            HEADER.replace("const struct COuter *nested_borrow", "const struct CBranch *nested_borrow"),
            HEADER.replace("int nested_optional(struct COuter *, const struct COuter *);",
                           "int nested_optional(const struct COuter *, const struct COuter *);"),
            HEADER.replace("struct COuter *nested_factory", "struct CBranch *nested_factory"),
        ):
            header.write_text(invalid, encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
        header.write_text(HEADER, encoding="utf-8")

        invalid_sources = (
            (DECL + 'enum Ordinary { Number } '
             'extern "C" struct CBad { Ordinary fieldValue as "field"; } void main() {}',
             "already-defined C struct type"),
            ('extern "C" void use_forward(CForward valueData); '
             'extern "C" struct CBad { CForward fieldValue as "field"; } '
             'extern "C" struct CForward { c_int numberValue as "number"; } void main() {}',
             "already-defined C struct type"),
            ('extern "C" struct CLoop { CLoop loopValue as "loop"; } void main() {}',
             "recursive inline struct"),
            ('extern "C" struct CLeaf { c_int numberValue as "number"; } '
             'extern "C" struct CBad { CLeaf? fieldValue as "field"; } void main() {}',
             "C struct fields cannot be nullable"),
            ('extern "C" struct CLeaf { char4? badValue as "bad"; } void main() {}',
             "C struct fields cannot be nullable"),
            (DECL + "void main() { COuter? xValue = null; unsafe { nested_widen(xValue, xValue); } }",
             "matching non-null local"),
            (DECL + "void main() { CBranch xValue; unsafe { nested_optional(xValue, xValue); } }",
             "matching local"),
        )
        for program, diagnostic in invalid_sources:
            source.write_text(program, encoding="utf-8")
            run(*command, status=1, contains=diagnostic)

        # C's own incomplete-layout rule also rejects a child defined after its
        # by-value parent.
        source.write_text(
            'extern "C" struct CLeaf { c_int numberValue as "number"; } '
            'extern "C" struct COuter { CLeaf leaf as "leaf"; } void main() {}',
            encoding="utf-8")
        header.write_text("#include <stdint.h>\nstruct CLeaf;\n"
                          "struct COuter { struct CLeaf leaf; };\n"
                          "struct CLeaf { int number; };\n", encoding="utf-8")
        run(*command, status=1, contains="C header signature validation failed")

        # The nested char4 validation is fatal at the library boundary and
        # cleanup must release owners before reporting MEO_FATAL.
        package = root / "lib"
        module = package / "src" / "lib"
        module.mkdir(parents=True)
        (package / "api.h").write_text(HEADER, encoding="utf-8")
        (package / "provider.c").write_text(PROVIDER, encoding="utf-8")
        library = package / ("provider.dylib" if sys.platform == "darwin" else "provider.a")
        if os.name == "nt":
            build_windows_coff_archive(compiler, package / "provider.c", library, root)
        elif sys.platform == "darwin":
            run(cc, "-std=c99", "-dynamiclib", "-install_name", library,
                "-o", library, package / "provider.c")
        else:
            library_object = package / "provider.o"
            run(cc, "-std=c99", "-fPIC", "-c", package / "provider.c", "-o", library_object)
            run("ar", "rcs", library, library_object)
        (package / "meo.toml").write_text(
            "[package]\nname = 'lib'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{library.name}']\n", encoding="utf-8")
        library_source = "module lib; " + DECL + (
            'export "C" int64 run() { unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'COuter outerValue; nested_invalidate(outerValue); } return 99; } '
            'export "C" int64 run_value() { unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'nested_invalid_value(); } return 99; } '
            'export "C" int64 run_borrow() { unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            'nested_borrow(null, 2); } return 99; } '
            'export "C" int64 count() { unsafe { return releases(); } }')
        (module / "main.meo").write_text(library_source, encoding="utf-8")
        bundle = Path(run(compiler, "build", cwd=package).stdout.strip())
        native_library = bundle / ("lib.dll" if os.name == "nt" else
                                   "liblib.dylib" if sys.platform == "darwin" else "liblib.so")
        run(sys.executable, Path(__file__).resolve(), "--consumer", native_library)
        print("PASS nested native C structs")


def consumer(path):
    library = ctypes.CDLL(str(path))
    prefix = "meo_p3_lib_"
    create = getattr(library, prefix + "context_create")
    destroy = getattr(library, prefix + "context_destroy")
    run = getattr(library, prefix + "run")
    run_value = getattr(library, prefix + "run_value")
    run_borrow = getattr(library, prefix + "run_borrow")
    count = getattr(library, prefix + "count")
    create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
    destroy.argtypes = [ctypes.c_void_p]
    run.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    run_value.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    run_borrow.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    count.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    control, fatal = ctypes.c_void_p(), ctypes.c_void_p()
    if create(ctypes.byref(control)) or create(ctypes.byref(fatal)):
        raise RuntimeError("library context creation failed")
    result = ctypes.c_int64(123)
    if run(fatal, ctypes.byref(result)) != 7 or result.value != 123:
        raise RuntimeError("invalid nested char4 did not report MEO_FATAL")
    released = ctypes.c_int64()
    if count(control, ctypes.byref(released)) or released.value != 1:
        raise RuntimeError("nested char4 fatal cleanup did not release its owner")
    if destroy(fatal) or create(ctypes.byref(fatal)):
        raise RuntimeError("library fatal context recreation failed")
    result.value = 123
    if run_value(fatal, ctypes.byref(result)) != 7 or result.value != 123:
        raise RuntimeError("invalid by-value nested char4 did not report MEO_FATAL")
    if count(control, ctypes.byref(released)) or released.value != 2:
        raise RuntimeError("by-value nested char4 fatal cleanup did not release its owner exactly once")
    if destroy(fatal) or create(ctypes.byref(fatal)):
        raise RuntimeError("library fatal context recreation failed")
    result.value = 123
    if run_borrow(fatal, ctypes.byref(result)) != 7 or result.value != 123:
        raise RuntimeError("invalid borrowed struct did not report MEO_FATAL")
    if run_borrow(fatal, ctypes.byref(result)) != 4 or result.value != 123:
        raise RuntimeError("borrowed struct fatal context was not poisoned")
    if count(control, ctypes.byref(released)) or released.value != 3:
        raise RuntimeError("borrowed struct fatal cleanup did not release its owner exactly once")
    if destroy(fatal) or destroy(control):
        raise RuntimeError("library context destruction failed")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--consumer":
        consumer(Path(sys.argv[2]))
    else:
        main()
