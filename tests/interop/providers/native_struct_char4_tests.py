#!/usr/bin/env python3
"""Exercise header-backed char4 fields, mutable borrows, and fatal cleanup."""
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


DECL = "import std.console { print }; " + '''\
extern "C" struct Letters { char4 v_first as "first"; char4 v_second as "second"; }
extern "C" struct LetterBox { Letters v_letters as "letters"; cstring v_text as "text"; NativePtr v_pointer as "pointer"; }
extern "C" struct WideBox { c_uintmax_t v_wide as "wide"; }
extern "C" void boxes_wide(c_inout WideBox[] v_a);
extern "C" c_int boxes_wide_result(c_inout WideBox[]? v_a);
extern "C" c_owned c_char boxes_wide_factory(c_inout WideBox[]? v_a);
extern "C" c_int boxes(c_inout LetterBox[]? v_a, c_in LetterBox[]? v_alias, int64 v_n, c_int v_kind);
extern "C" c_borrow c_int boxes_borrow(c_inout LetterBox[] v_a, c_int v_kind);
extern "C" c_owned c_char boxes_factory(c_inout LetterBox[] v_a, c_int v_kind);
extern "C" c_int mutate(c_inout Letters v_one, c_inout Letters v_two,
                        c_in Letters v_alias, c_int v_kind);
extern "C" void change(c_inout Letters v_one, c_int v_kind);
extern "C" char4 change_result(c_inout Letters v_one, c_int v_kind);
extern "C" c_int read_fields(c_in Letters v_one);
extern "C" NativePtr open_resource();
extern "C" NativePtr open_mutate(c_inout Letters v_one, c_inout Letters v_two, c_int v_kind);
extern "C" void release_resource(NativePtr v_pointer);
extern "C" c_int releases();
extern "C" c_int array_mutate(c_inout char4[]? v_a, c_inout char4[] v_b,
                              c_in char4[] v_alias, int64 v_n, c_int v_kind);
extern "C" c_int array_optional(c_inout char4[]? v_a, c_in char4[]? v_b, c_int v_kind);
extern "C" void array_void(c_inout char4[] v_a, c_in int32[] v_other, c_int v_kind);
extern "C" c_borrow char4 array_borrow(c_inout char4[] v_a, c_int v_kind);
extern "C" c_owned c_char array_factory(c_inout char4[] v_a, c_int v_kind);
extern "C" void array_release(c_inout c_char v_p);
'''
HEADER = '''\
#include <stdint.h>
struct Letters { uint32_t first; uint32_t second; };
struct LetterBox { struct Letters letters; const char *text; void *pointer; };
struct WideBox { uintmax_t wide; };
void boxes_wide(struct WideBox *);
int boxes_wide_result(struct WideBox *);
char *boxes_wide_factory(struct WideBox *);
int boxes(struct LetterBox *, const struct LetterBox *, int64_t, int);
int *boxes_borrow(struct LetterBox *, int);
char *boxes_factory(struct LetterBox *, int);
int mutate(struct Letters *, struct Letters *, const struct Letters *, int);
void change(struct Letters *, int);
uint32_t change_result(struct Letters *, int);
int read_fields(const struct Letters *);
void *open_resource(void);
void *open_mutate(struct Letters *, struct Letters *, int);
void release_resource(void *);
int releases(void);
int array_mutate(uint32_t *, uint32_t *, const uint32_t *, int64_t, int);
int array_optional(uint32_t *, const uint32_t *, int);
void array_void(uint32_t *, const int32_t *, int);
uint32_t *array_borrow(uint32_t *, int);
char *array_factory(uint32_t *, int);
void array_release(char *);
'''
PROVIDER = '''\
#include "api.h"
#include <stdio.h>
#include <stdlib.h>
static int count, live, registered, wide_called;
static void wide_event(char event) {
    FILE *file = fopen("wide-events", "ab");
    if (!file || fputc(event, file) == EOF || fclose(file)) abort();
}
static void check_resources(void) { if (live) { fputs("native resource leak\\n", stderr); _Exit(94); } }
int releases(void) { return count; }
void *open_resource(void) {
    if (!registered) { if (atexit(check_resources)) abort(); registered = 1; }
    void *p = malloc(1);
    if (!p) abort();
    ++live;
    return p;
}
void release_resource(void *p) {
    if (p) {
        if (--live < 0) abort();
        ++count; free(p);
        if (wide_called) wide_event('c');
    }
}
static uint32_t scalar(int kind) {
    return kind == 0 ? UINT32_C(66) :
           kind == 1 ? UINT32_C(0xd800) :
           kind == 2 ? UINT32_C(0x110000) : UINT32_MAX;
}
int boxes(struct LetterBox *a, const struct LetterBox *alias, int64_t n, int kind) {
    static int target;
    if (!n) {
        if (kind == 2) return !a && !alias;
        if (kind == 1) return !a && alias ? 2 : 0;
        return a && a == alias;
    }
    if (a != alias) abort();
    if (!a || n != 4 || a[3].letters.first != 65) abort();
    a[3].letters.second = scalar(kind);
    a[3].text = "borrowed";
    a[3].pointer = &target;
    return 17;
}
void boxes_wide(struct WideBox *a) { a[0].wide = 1; }
int boxes_wide_result(struct WideBox *a) {
    if (a) {
        if (a[0].wide != 1) abort();
        a[0].wide = 2;
    }
    wide_called = 1;
    wide_event('x');
    return 17;
}
char *boxes_wide_factory(struct WideBox *a) {
    char *result = open_resource();
    boxes_wide_result(a);
    return result;
}
int *boxes_borrow(struct LetterBox *a, int kind) {
    static int result = 5;
    a[1].letters.second = scalar(kind);
    return &result;
}
char *boxes_factory(struct LetterBox *a, int kind) {
    char *result = open_resource();
    a[1].letters.second = scalar(kind);
    return result;
}
int mutate(struct Letters *a, struct Letters *b, const struct Letters *alias, int kind) {
    a->first = 0;
    a->second = UINT32_C(0xe9);
    if (!kind) {
        if (alias != a || alias->second != UINT32_C(0xe9)) abort();
        b->first = UINT32_C(0x1f600);
        b->second = UINT32_C(0x10ffff);
    } else {
        b->second = scalar(kind);
    }
    return 17;
}
void change(struct Letters *a, int kind) { a->first = scalar(kind); }
uint32_t change_result(struct Letters *a, int kind) { change(a, kind); return UINT32_C(0xe9); }
int read_fields(const struct Letters *a) { return a->first == 0 && a->second == UINT32_C(0xe9); }
void *open_mutate(struct Letters *a, struct Letters *b, int kind) {
    mutate(a, b, a, kind);
    return open_resource();
}
int array_mutate(uint32_t *a, uint32_t *b, const uint32_t *alias, int64_t n, int kind) {
    if (a != alias) abort();
    if (!n) { if (!a || a != b) abort(); return 1; }
    if (!a || !b || n != 4 || a[0] != 65 || a[3] != 66) abort();
    a[0] = 0; a[1] = 0xd7ff; a[2] = 0xe000; a[3] = 0x10ffff;
    if (kind) b[3] = scalar(kind);
    return 17;
}
int array_optional(uint32_t *a, const uint32_t *b, int kind) {
    if (kind && a) a[0] = scalar(kind);
    return !a && !b;
}
void array_void(uint32_t *a, const int32_t *other, int kind) {
    if (!other || *other != 9) abort();
    a[1] = scalar(kind);
}
uint32_t *array_borrow(uint32_t *a, int kind) {
    static uint32_t result = 65;
    a[1] = scalar(kind);
    return &result;
}
char *array_factory(uint32_t *a, int kind) {
    char *result = open_resource();
    a[1] = scalar(kind);
    return result;
}
void array_release(char *p) { release_resource(p); }
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    cc = args.cc.resolve()
    flags = []
    if os.name == "nt":
        cc = compiler.parent / "llvm" / "bin" / "clang.exe"
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={compiler.parent / 'mingw'}",
                 f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                 "-rtlib=libgcc", "-static"]
    with tempfile.TemporaryDirectory(prefix="meo-native-char4-fields-") as directory:
        root = Path(directory)
        temp = root / "temp"
        temp.mkdir()
        env = dict(os.environ, TMP=str(temp), TEMP=str(temp), TMPDIR=str(temp))

        def run(*command, status=0, contains=None, cwd=root):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=env,
                                    capture_output=True, text=True, encoding="utf-8", timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(temp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(temp.iterdir())}")
            return result

        header, provider = root / "api.h", root / "provider.c"
        source, generated = root / "program.meo", root / "program.c"
        executable = root / ("probe.exe" if os.name == "nt" else "probe")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        build = [cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                 "-o", executable, TESTS / "memory/allocations/providers/allocation_probe.c", provider]
        if os.name != "nt":
            build.append("-lm")

        def emit(body):
            source.write_text(DECL +
                              "int64 grow_chars(List<char4> w_data) { "
                              "w_data?.reserve(128); w_data?.add('A'); "
                              "w_data?.add('A'); w_data?.add('B'); return 4; }\n" +
                              "int64 grow_boxes(List<LetterBox> w_data) { "
                              "w_data?.reserve(128); w_data?.add(LetterBox(Letters('A', 'B'), null, null)); "
                              "w_data?.add(LetterBox(Letters('A', 'B'), null, null)); "
                              "w_data?.add(LetterBox(Letters('A', 'B'), null, null)); return 4; }\n" +
                              "void main() { " + body + " }\n", encoding="utf-8")
            run(*command)
            run(*build)

        emit("Letters v_a = Letters('A', 'x'); Letters v_b; "
             "v_a.v_first = (0).toChar4(); v_a.v_second = 'é'; "
             "unsafe { print(read_fields(v_a)); print(mutate(v_a, v_b, v_a, 0)); } "
             "print(v_a.v_first.toInt64() == 0 && v_a.v_second == 'é'); "
             "print(v_b.v_first == '😀' && v_b.v_second.toInt64() == 1114111); "
             "unsafe { print(mutate(v_a, v_a, v_a, 0)); } "
             "print(v_a.v_first == '😀' && v_a.v_second.toInt64() == 1114111);")
        if run(executable).stdout.splitlines() != ["1", "17", "true", "true", "17", "true"]:
            raise RuntimeError("native char4 field values or aliasing failed")

        array_setup = ("List<char4> s_a = new List<char4>(); "
                       "s_a.add('A'); s_a.add('A'); s_a.add('A'); s_a.add('B'); "
                       "List<char4> s_b = new List<char4>(); "
                       "s_b.add('A'); s_b.add('A'); s_b.add('A'); s_b.add('B'); "
                       "List<int32> s_other = new List<int32>(); s_other.add(9); ")
        emit("unsafe { print(array_optional(null, null, 0)); } "
             "List<char4> s_empty = new List<char4>(); "
             "unsafe { print(array_mutate(s_empty, s_empty, s_empty, 0, 0)); } "
             "s_empty.reserve(4); unsafe { print(array_mutate(s_empty, s_empty, s_empty, 0, 0)); } "
             + array_setup +
             "unsafe { print(array_mutate(s_a, s_b, s_a, 4, 0)); } "
             "print(s_a[0].toInt64()); print(s_a[1].toInt64()); "
             "print(s_a[2].toInt64()); print(s_a[3].toInt64()); "
             "List<char4> s_late = new List<char4>(); s_late.add('A'); "
             "unsafe { print(array_mutate(s_late, s_late, s_late, grow_chars(s_late), 0)); "
             "array_void(s_late, s_other, 0); print((array_borrow(s_late, 0) ?? 'X') == 'A'); "
             "NativeResource s_new = new NativeResource(array_factory(s_late, 0), array_release); } "
             "print(s_late[1] == 'B');")
        if run(executable).stdout.splitlines() != ["1", "1", "1", "17", "0", "55295", "57344", "1114111",
                                                   "17", "true", "true"]:
            raise RuntimeError("native char4 array boundary roundtrip failed")

        box_setup = ("List<LetterBox> s_boxes = new List<LetterBox>(); "
                     "s_boxes.add(LetterBox(Letters('A', 'B'), null, null)); "
                     "s_boxes.add(LetterBox(Letters('A', 'B'), null, null)); ")
        emit("unsafe { print(boxes(null, null, 0, 2)); } "
             "List<LetterBox> s_empty = new List<LetterBox>(); "
             "unsafe { print(boxes(null, s_empty, 0, 1)); } "
             "unsafe { print(boxes(s_empty, s_empty, 0, 0)); } "
             "s_empty.reserve(4); unsafe { print(boxes(s_empty, s_empty, 0, 0)); } " +
             "s_empty.clear(); unsafe { print(boxes(s_empty, s_empty, 0, 0)); } " +
             box_setup +
             "s_boxes.removeAt(1); unsafe { print(boxes(s_boxes, s_boxes, grow_boxes(s_boxes), 0)); } "
             "print(s_boxes[3].v_letters.v_second == 'B'); "
             "print(s_boxes[3].v_text != null); print(s_boxes[3].v_pointer != null);")
        if run(executable).stdout.splitlines() != ["1", "2", "1", "1", "1", "17", "true", "true", "true"]:
            raise RuntimeError("nested struct array identity, growth, or borrowed fields failed")
        for operation in ("boxes_borrow(s_boxes, 1);",
                          "NativeResource s_new = new NativeResource(boxes_factory(s_boxes, 1), array_release);"):
            emit(box_setup + "unsafe { NativeResource s_resource = new NativeResource("
                 "open_resource(), release_resource); " + operation + ' print("UNREACHABLE"); }')
            run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("struct array allocation sweep missed failures")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected struct array allocation failure {failure}: {text}")
        else:
            raise RuntimeError("struct array allocation sweep exceeded its limit")
        emit("List<LetterBox> s_boxes = new List<LetterBox>(); "
             "s_boxes.add(LetterBox(Letters('A', 'B'), null, null)); "
             "unsafe { NativeResource s_resource = new NativeResource(open_resource(), release_resource); "
             "boxes(s_boxes, s_boxes, grow_boxes(s_boxes), 1); }")
        run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
        emit("List<WideBox> s_wide = new List<WideBox>(); s_wide.add(WideBox(1)); "
             "unsafe { NativeResource s_resource = new NativeResource(open_resource(), release_resource); "
             "boxes_wide(s_wide); }")
        code = generated.read_text(encoding="utf-8")
        helper = re.search(r"static uint64_t meo_native_uintmax_result\(uintmax_t value\) \{\n.*?\n\}",
                           code, re.DOTALL)
        guard = "if (UINTMAX_MAX > UINT64_MAX)"
        if not helper or helper.group().count(guard) != 1:
            raise RuntimeError("could not locate struct array integer width guard")
        generated.write_text(code.replace(helper.group(), helper.group().replace(guard, "if (1)", 1), 1),
                             encoding="utf-8")
        run(*build)
        run(executable, status=1, contains="MEO unsupported C integer width for uintmax_t")

        # Simulate ONLY the generated native-to-Meo result width guard, not
        # UINTMAX_MAX or the input conversion. The provider must run first.
        # This is branch coverage for an unsupported ABI, not a wide host ABI.
        events = root / "wide-events"
        for operation, expected_events in (
            ("boxes_wide_result(s_wide);", "xc"),  # discarded non-void result
            ("NativeResource s_new = new NativeResource("
             "boxes_wide_factory(s_wide), array_release);", "xcc"),
        ):
            for present in (False, True):
                emit("List<WideBox> s_wide = new List<WideBox>(); s_wide.add(WideBox(1)); "
                     "unsafe { NativeResource s_resource = new NativeResource(open_resource(), release_resource); "
                     + (operation if present else operation.replace("(s_wide)", "(null)")) +
                     ' print("after"); }')
                code = generated.read_text(encoding="utf-8")
                helper = re.search(
                    r"static uint64_t meo_native_uintmax_result\(uintmax_t value\) \{\n.*?\n\}",
                    code, re.DOTALL)
                if not helper or helper.group().count(guard) != 1:
                    raise RuntimeError("could not locate nullable struct array result width guard")
                generated.write_text(
                    code.replace(helper.group(), helper.group().replace(guard, "if (1)", 1), 1),
                    encoding="utf-8")
                run(*build)
                if present:
                    result = run(executable, status=1,
                                 contains="MEO unsupported C integer width for uintmax_t")
                    if (result.stdout or result.stderr.strip() !=
                            "MEO unsupported C integer width for uintmax_t"):
                        raise RuntimeError("nullable wide array did not fail before returning to Meo")
                elif run(executable).stdout.splitlines() != ["after"]:
                    raise RuntimeError("null wide array incorrectly entered copyback validation")
                if not events.exists() or events.read_text(encoding="utf-8") != expected_events:
                    raise RuntimeError("nullable wide array call/release events were not exactly " + expected_events)
                events.unlink()

        for kind in (1, 2, 3):
            for operation in (
                f"array_mutate(s_a, s_b, s_a, 4, {kind});",
                f"array_mutate(s_a, s_a, s_a, 4, {kind});",
                f"array_optional(s_a, null, {kind});",
                f"array_void(s_a, s_other, {kind});",
                f"array_borrow(s_a, {kind});",
                f"NativeResource s_new = new NativeResource(array_factory(s_a, {kind}), array_release);",
            ):
                emit(array_setup + "unsafe { NativeResource s_resource = new NativeResource("
                     "open_resource(), release_resource); " + operation + ' print("UNREACHABLE"); }')
                result = run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
                if "UNREACHABLE" in result.stdout:
                    raise RuntimeError("invalid native array reached Meo code")
            emit("List<char4> s_late = new List<char4>(); s_late.add('A'); "
                 f"unsafe {{ array_mutate(s_late, s_late, s_late, grow_chars(s_late), {kind}); "
                 'print("UNREACHABLE"); }')
            result = run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
            if "UNREACHABLE" in result.stdout:
                raise RuntimeError("late-grown invalid native array reached Meo code")
        # Sweep the factory case, including ownership established immediately
        # before post-call validation fails.
        emit(array_setup + "unsafe { NativeResource s_resource = new NativeResource("
             "open_resource(), release_resource); NativeResource s_new = new NativeResource("
             "array_factory(s_a, 1), array_release); }")
        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("array allocation sweep did not exercise a failure")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected array allocation failure {failure}: {text}")
        else:
            raise RuntimeError("array allocation sweep exceeded its limit")

        # Probe both fields, each mutable parameter, duplicate aliases, void and
        # non-void results, and the separately lowered NativeResource factory.
        for kind in (1, 2, 3):
            for operation in (
                f"print(mutate(v_a, v_b, v_a, {kind}));",
                f"print(mutate(v_a, v_a, v_a, {kind}));",
                f"change(v_a, {kind});",
                f"print(change_result(v_a, {kind}) == 'é');",
                f"NativeResource s_other = new NativeResource(open_mutate(v_a, v_b, {kind}), release_resource);",
            ):
                emit("NativeBuffer s_buffer = new NativeBuffer(3); Letters v_a; Letters v_b; "
                     "unsafe { NativeResource s_resource = new NativeResource(open_resource(), release_resource); "
                     + operation + ' print("UNREACHABLE"); }')
                result = run(executable, status=1, contains="MEO invalid Unicode scalar from native function")
                if "UNREACHABLE" in result.stdout:
                    raise RuntimeError("invalid native field reached Meo code")

        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("allocation sweep did not exercise a failure")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected allocation failure {failure}: {text}")
        else:
            raise RuntimeError("allocation sweep exceeded its limit")

        source.write_text(DECL + "void main() {}", encoding="utf-8")
        bad_headers = [HEADER.replace("uint32_t first;", f"{wrong} first;")
                       for wrong in ("int32_t", "float", "char")]
        bad_headers += [
            HEADER.replace("uint32_t first; uint32_t second;", "uint32_t second; uint32_t first;"),
            HEADER.replace("struct Letters {", "struct __attribute__((packed)) Letters {"),
        ]
        for bad_header in bad_headers:
            header.write_text(bad_header, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("invalid header modified output")
        header.write_text(HEADER, encoding="utf-8")
        for declaration, prototype in (
            ("c_inout char4[]?", "const uint32_t *"),
            ("c_in char4[]?", "uint32_t *"),
            ("c_inout char4[]?", "int32_t *"),
            ("c_inout char4[]?", "void *"),
        ):
            source.write_text(f'extern "C" void bad({declaration} v_a); void main() {{}}', encoding="utf-8")
            header.write_text(f"#include <stdint.h>\nvoid bad({prototype});\n", encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
        for declaration, prototype in (
            ("c_inout LetterBox[]", "const struct LetterBox *"),
            ("c_in LetterBox[]", "struct LetterBox *"),
            ("c_inout LetterBox[]", "void *"),
            ("c_in LetterBox[]", "const struct Letters *"),
        ):
            source.write_text(DECL.split('extern "C" c_int boxes', 1)[0] +
                              f'extern "C" void bad({declaration} v_a); void main() {{}}',
                              encoding="utf-8")
            header.write_text(HEADER + f"\nvoid bad({prototype});\n", encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
        header.write_text(HEADER + "\nvoid bad(struct LetterBox *);\n", encoding="utf-8")
        for body in (
            "unsafe { bad(null); }",
            "List<Letters> s_a = new List<Letters>(); unsafe { bad(s_a); }",
            "List<LetterBox> s_a = new List<LetterBox>(); List<LetterBox> w_a = s_a; unsafe { bad(w_a); }",
            "unsafe { bad(new List<LetterBox>()); }",
        ):
            source.write_text(DECL.split('extern "C" c_int boxes', 1)[0] +
                              'extern "C" void bad(c_inout LetterBox[] v_a); void main() { ' + body + ' }',
                              encoding="utf-8")
            run(*command, status=1, contains="strong List<LetterBox> local")
        for declaration in (
            'enum Plain { Zero } extern "C" void bad(c_in Plain[] v_a);',
            'extern "C" void bad(c_in Later[] v_a); '
            'extern "C" struct Later { int64 v_x as "x"; }',
        ):
            source.write_text(declaration + " void main() {}", encoding="utf-8")
            run(*command, status=1, contains="already-defined C struct type")
        header.write_text("#include <stdint.h>\nvoid bad(uint32_t *);\n", encoding="utf-8")
        for body in (
            "unsafe { bad(null); }",
            "List<uint32> s_a = new List<uint32>(); unsafe { bad(s_a); }",
            "List<char4?> s_a = new List<char4?>(); unsafe { bad(s_a); }",
            "List<char4> s_a = new List<char4>(); List<char4> w_a = s_a; unsafe { bad(w_a); }",
            "unsafe { bad(new List<char4>()); }",
        ):
            source.write_text('extern "C" void bad(c_inout char4[] v_a); void main() { ' + body + ' }',
                              encoding="utf-8")
            run(*command, status=1, contains="strong List<char4> local")
        header.write_text(HEADER, encoding="utf-8")
        source.write_text('extern "C" struct Bad { char4? v_bad as "bad"; } void main() {}',
                          encoding="utf-8")
        run(*command, status=1, contains="C struct fields cannot be nullable")

        # Exercise the library fatal boundary, poisoned context, and exact
        # release count, including ownership of a returned factory handle.
        package = root / "lib"
        module = package / "src" / "lib"
        module.mkdir(parents=True)
        (package / "api.h").write_text(HEADER, encoding="utf-8")
        (package / "provider.c").write_text(PROVIDER, encoding="utf-8")
        native_library = package / ("provider.dylib" if sys.platform == "darwin" else "provider.a")
        if os.name == "nt":
            build_windows_coff_archive(compiler, package / "provider.c", native_library, root)
        elif sys.platform == "darwin":
            # Keep the provider at an absolute install name so ctypes can load
            # the package dylib without relying on a dyld environment override.
            run(cc, "-std=c99", "-dynamiclib", "-install_name", native_library,
                "-o", native_library, package / "provider.c")
        else:
            obj = package / "provider.o"
            run(cc, "-std=c99", "-fPIC", "-c", package / "provider.c", "-o", obj)
            run("ar", "rcs", native_library, obj)
        (package / "meo.toml").write_text(
            "[package]\nname = 'lib'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{native_library.name}']\n", encoding="utf-8")
        (module / "main.meo").write_text(
            "module lib; " + DECL +
            'export "C" int64 run(int64 v_kind, bool v_factory) { Letters v_a; Letters v_b; '
            'unsafe { NativeResource s_owner = new NativeResource(open_resource(), release_resource); '
            'if (v_factory) { NativeResource s_other = new NativeResource('
            'open_mutate(v_a, v_b, v_kind), release_resource); } '
            'else { mutate(v_a, v_b, v_a, v_kind); } } return 99; } '
            'export "C" int64 run_array(int64 v_kind, bool v_factory) { '
            'List<char4> s_a = new List<char4>(); s_a.add(\'A\'); s_a.add(\'A\'); '
            'unsafe { NativeResource s_owner = new NativeResource(open_resource(), release_resource); '
            'if (v_factory) { NativeResource s_other = new NativeResource('
            'array_factory(s_a, v_kind), array_release); } '
            'else { array_borrow(s_a, v_kind); } } return 99; } '
            'export "C" int64 run_boxes(int64 v_kind, bool v_factory) { '
            "List<LetterBox> s_a = new List<LetterBox>(); "
            "s_a.add(LetterBox(Letters('A', 'B'), null, null)); "
            "s_a.add(LetterBox(Letters('A', 'B'), null, null)); "
            'unsafe { NativeResource s_owner = new NativeResource(open_resource(), release_resource); '
            'if (v_factory) { NativeResource s_other = new NativeResource('
            'boxes_factory(s_a, v_kind), array_release); } '
            'else { boxes_borrow(s_a, v_kind); } } return 99; } '
            'export "C" int64 count() { unsafe { return releases(); } }', encoding="utf-8")
        bundle = Path(run(compiler, "build", cwd=package).stdout.strip())
        library = bundle / ("lib.dll" if os.name == "nt" else
                            "liblib.dylib" if sys.platform == "darwin" else "liblib.so")
        run(sys.executable, Path(__file__).resolve(), "--consumer", library)
        print("PASS native char4 struct fields")


def consumer(path):
    lib = ctypes.CDLL(str(path))
    prefix = "meo_p3_lib_"
    create = getattr(lib, prefix + "context_create")
    destroy = getattr(lib, prefix + "context_destroy")
    call = getattr(lib, prefix + "run")
    call_array = getattr(lib, prefix + "run_array")
    call_boxes = getattr(lib, prefix + "run_boxes")
    count = getattr(lib, prefix + "count")
    create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
    destroy.argtypes = [ctypes.c_void_p]
    call.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.c_uint8, ctypes.POINTER(ctypes.c_int64)]
    call_array.argtypes = call.argtypes
    call_boxes.argtypes = call.argtypes
    count.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    control = ctypes.c_void_p()
    if create(ctypes.byref(control)):
        raise RuntimeError("could not create library context")
    previous = 0
    for kind in (1, 2, 3):
        for selected, factory in ((call, 0), (call, 1), (call_array, 0), (call_array, 1),
                                  (call_boxes, 0), (call_boxes, 1)):
            context, value = ctypes.c_void_p(), ctypes.c_int64(123)
            if create(ctypes.byref(context)) or selected(context, kind, factory, ctypes.byref(value)) != 7:
                raise RuntimeError("invalid library field did not report MEO_FATAL")
            if value.value != 123 or count(control, ctypes.byref(value)):
                raise RuntimeError("library result was modified or count failed")
            previous += 1 + factory
            if value.value != previous:
                raise RuntimeError("native resources were not released exactly once")
            value.value = 123
            if selected(context, kind, factory, ctypes.byref(value)) != 4 or value.value != 123:
                raise RuntimeError("library context was not poisoned")
            if destroy(context) or count(control, ctypes.byref(value)) or value.value != previous:
                raise RuntimeError("library destruction repeated cleanup")
    if destroy(control):
        raise RuntimeError("library context destruction failed")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--consumer":
        consumer(Path(sys.argv[2]))
    else:
        main()
