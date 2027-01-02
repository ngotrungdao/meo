#!/usr/bin/env python3
"""Native C struct value calls, ABI, validation and fatal boundaries."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import ctypes
import os
import subprocess
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive
from tests.interop.providers.native_struct_c_integer_tests import ALIASES


DECL = "import std.console { print }; " + '''
extern "C" struct Mixed {
    int32 integerValue as "integer"; float64 realValue as "real";
    char4 letter as "letter"; char4 secondValue as "second"; c_long longValue as "native_long";
    c_size_t sizeValue as "native_size";
}
extern "C" struct Pair { float32 aValue as "a"; float32 bValue as "b"; }
extern "C" struct Combo { float64 realValue as "real"; int64 intValue as "integer"; }
extern "C" struct Small { bool flagValue as "flag"; int16 countValue as "count"; }
extern "C" Mixed transform(Mixed valueData, c_int kindValue);
extern "C" Pair pair(Pair valueData);
extern "C" c_int bump(c_inout Pair valueData);
extern "C" Pair snapshot(Pair valueData, c_int markerValue);
extern "C" Combo combo(Combo valueData);
extern "C" Small small(Small valueData);
extern "C" NativePtr open_resource();
extern "C" void release_resource(NativePtr pointerValue);
extern "C" c_int releases();
'''
HEADER = '''
#include <stdint.h>
#include <stddef.h>
struct Mixed { int32_t integer; double real; uint32_t letter; uint32_t second; long native_long; size_t native_size; };
struct Pair { float a; float b; };
struct Combo { double real; int64_t integer; };
struct Small { _Bool flag; int16_t count; };
struct Mixed transform(struct Mixed, int);
struct Pair pair(struct Pair);
int bump(struct Pair *);
struct Pair snapshot(struct Pair, int);
struct Combo combo(struct Combo);
struct Small small(struct Small);
void *open_resource(void);
void release_resource(void *);
int releases(void);
'''
PROVIDER = '''
#include "api.h"
#include <stdlib.h>
static int count, live, registered;
static void check(void) { if (live) _Exit(94); }
void *open_resource(void) {
    if (!registered) { if (atexit(check)) abort(); registered = 1; }
    void *p = malloc(1); if (!p) abort(); ++live; return p;
}
void release_resource(void *p) { if (p) { --live; ++count; free(p); } }
int releases(void) { return count; }
struct Mixed transform(struct Mixed v, int kind) {
    if (v.integer != 17 || v.real != 2.5 || v.letter != 0x1f600 || v.second != 0xe9 ||
        v.native_long != -9 || v.native_size != 42) abort();
    v.integer += 3; v.real += 1.25; v.native_long -= 1; v.native_size += 1;
    v.letter = kind == 1 ? 0xd800 : 0x10ffff;
    v.second = kind == 2 ? 0x110000 : kind == 3 ? UINT32_MAX : 0xe9;
    return v;
}
struct Pair pair(struct Pair v) { v.a += 1; v.b += 2; return v; }
int bump(struct Pair *v) { v->a = 9; return 7; }
struct Pair snapshot(struct Pair v, int marker) { if (marker != 7) abort(); return v; }
struct Combo combo(struct Combo v) { v.real += 0.5; v.integer += 2; return v; }
struct Small small(struct Small v) { v.flag = !v.flag; ++v.count; return v; }
'''
VALUE = "Mixed(17, 2.5, '😀', 'é', -9, 42)"

DECL += ('extern "C" struct Aliases { ' +
         "".join(f'{vo} field{vo} as "{vo}_field"; ' for vo, *_ in ALIASES) +
         '}\nextern "C" Aliases aliases(Aliases valueData);\n')
HEADER += ("struct Aliases { " +
           "".join(f"{ctype} {vo}_field; " for vo, ctype, *_ in ALIASES) +
           "};\nstruct Aliases aliases(struct Aliases);\n")
PROVIDER += ("struct Aliases aliases(struct Aliases v) {\n" +
             "".join(f"    if (v.{vo}_field != 0) abort(); "
                     f"v.{vo}_field = {1 if vo == 'c_char' else -1 if signed else 255};\n"
                     for vo, _, _, _, signed in ALIASES) +
             "    return v;\n}\n")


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
    with tempfile.TemporaryDirectory(prefix="meo-struct-value-") as directory:
        root = Path(directory)
        tmp = root / "temp"
        tmp.mkdir()
        env = dict(os.environ, TMP=str(tmp), TEMP=str(tmp), TMPDIR=str(tmp))

        def run(*command, status=0, contains=None, cwd=root):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=env,
                                    capture_output=True, text=True, encoding="utf-8", timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(tmp.iterdir()):
                raise RuntimeError(f"temporary files left behind: {list(tmp.iterdir())}")
            return result

        header, provider = root / "api.h", root / "api.c"
        source, generated = root / "program.meo", root / "program.c"
        obj, exe = root / "provider.o", root / ("program.exe" if os.name == "nt" else "program")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        run(cc, *flags, "-std=c99", "-c", provider, "-o", obj)

        def emit(body):
            source.write_text(DECL + "void main() { " + body + " }", encoding="utf-8")
            run(*command)
            run(cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                "-o", exe, TESTS / "memory/allocations/providers/allocation_probe.c", obj,
                *([] if os.name == "nt" else ["-lm"]))

        emit(f"Mixed original = {VALUE}; Mixed resultValue; "
             "unsafe { resultValue = transform(original, 0); } "
             f"print(original == {VALUE}); "
             "print(resultValue.integerValue == 20 && resultValue.realValue == 3.75 && "
             "resultValue.letter.toInt64() == 1114111 && resultValue.longValue == -10 && resultValue.sizeValue == 43); "
             "Pair pairValue = Pair(1.0, 3.0); Pair result_pair; "
             "unsafe { result_pair = pair(pairValue); } "
             "print(pairValue == Pair(1.0, 3.0)); print(result_pair == Pair(2.0, 5.0)); "
             "unsafe { result_pair = snapshot(pairValue, bump(pairValue)); } "
             "print(pairValue == Pair(9.0, 3.0)); print(result_pair == Pair(1.0, 3.0)); "
             "Combo combo; unsafe { combo = combo(Combo(1.5, 7)); } "
             "print(combo == Combo(2.0, 9)); "
             "Small small; unsafe { small = small(Small(true, 5)); } "
             "print(small == Small(false, 6)); "
             "Aliases aliasesValue; Aliases alias_result; "
             "unsafe { alias_result = aliases(aliasesValue); } " +
             "".join(f"print(aliasesValue.field{vo} == 0 && alias_result.field{vo} == "
                     f"{1 if vo == 'c_char' else -1 if signed else 255}); "
                     for vo, _, _, _, signed in ALIASES) +
             f"unsafe {{ print(transform({VALUE}, 0).integerValue); }}")
        if run(exe).stdout.splitlines() != ["true"] * (8 + len(ALIASES)) + ["20"]:
            raise RuntimeError("native struct by-value ABI or copy semantics failed")

        for kind in (1, 2, 3):
            for operation in (f"Mixed badValue = transform({VALUE}, {kind});",
                              f"transform({VALUE}, {kind});",
                              f"print(transform({VALUE}, {kind}).integerValue);"):
                emit("own NativeBuffer buffer = new NativeBuffer(3); "
                     "unsafe { own NativeResource resource = new NativeResource(open_resource(), release_resource); "
                     + operation + ' print("UNREACHABLE"); }')
                result = run(exe, status=1, contains="MEO invalid Unicode scalar from native function")
                if "UNREACHABLE" in result.stdout:
                    raise RuntimeError("invalid result escaped validation")

        for failure in range(1, 65):
            result = run(exe, failure, status=1)
            text = result.stdout + result.stderr
            if "MEO invalid Unicode scalar from native function" in text:
                if failure == 1:
                    raise RuntimeError("allocation sweep did not exercise a failure")
                break
            if "allocation failed" not in text.lower():
                raise RuntimeError(f"unexpected allocation failure {failure}: {text}")
        else:
            raise RuntimeError("allocation sweep exceeded its limit")

        header.write_text(HEADER + "\nstruct Later { int64_t value; };\n"
                          "struct Later later(struct Later);\n", encoding="utf-8")
        source.write_text('import std.console { print }; '
                          'extern "C" Later later(Later valueData); '
                          'extern "C" struct Later { int64 valueData as "value"; } '
                          'void main() { Later valueData; unsafe { valueData = later(Later(8)); } '
                          'print(valueData.valueData); }', encoding="utf-8")
        later = root / "later.c"
        later.write_text('#include "api.h"\nstruct Later later(struct Later v) '
                         '{ ++v.value; return v; }\n', encoding="utf-8")
        run(*command)
        run(cc, *flags, "-std=c99", "-I", root, "-o", exe, generated, later,
            *([] if os.name == "nt" else ["-lm"]))
        if run(exe).stdout.strip() != "9":
            raise RuntimeError("forward-declared C struct value call failed")
        header.write_text(HEADER, encoding="utf-8")

        source.write_text(DECL + "void main() {}", encoding="utf-8")
        for bad in (
            HEADER.replace("struct Mixed transform(struct Mixed, int);",
                           "struct Other { int32_t integer; double real; uint32_t letter; "
                           "uint32_t second; long native_long; size_t native_size; };\n"
                           "struct Other transform(struct Mixed, int);"),
            HEADER.replace("struct Mixed transform(struct Mixed, int);",
                           "struct Other { int32_t integer; double real; uint32_t letter; "
                           "uint32_t second; long native_long; size_t native_size; };\n"
                           "struct Mixed transform(struct Other, int);"),
            HEADER.replace("struct Mixed transform(struct Mixed, int);",
                           "struct Pair transform(struct Mixed, int);"),
            HEADER.replace("struct Mixed transform(struct Mixed, int);",
                           "struct Mixed transform(struct Pair, int);"),
            HEADER.replace("struct Mixed transform(struct Mixed, int);",
                           "struct Mixed transform(const struct Mixed *, int);"),
            HEADER.replace("double real;", "int64_t real;"),
        ):
            header.write_text(bad, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("invalid header changed generated output")
        header.write_text(HEADER, encoding="utf-8")
        # A provider including the supplied header must itself agree with it.
        bad_provider = root / "bad_provider.c"
        bad_provider.write_text('#include "api.h"\nstruct Pair transform(struct Pair v, int k) '
                                '{ (void)k; return v; }\n', encoding="utf-8")
        run(cc, *flags, "-std=c99", "-c", bad_provider, "-o", root / "bad.o", status=1)
        for invalid in (
            'enum Ordinary { Zero } extern "C" Ordinary bad(); void main() {}',
            'enum Ordinary { Zero } extern "C" void bad(Ordinary xValue); void main() {}',
            'class Ordinary { string xValue; } extern "C" Ordinary bad(); void main() {}',
            'extern "C" struct C { int64 xValue as "x"; } export "C" C bad() { return C(1); } void main() {}',
            'extern "C" struct C { int64 xValue as "x"; } extern "C" C? bad(); void main() {}',
            'extern "C" struct C { int64 xValue as "x"; } extern "C" void bad(C? xValue); void main() {}',
        ):
            source.write_text(invalid, encoding="utf-8")
            run(*command, status=1)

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
            run(cc, "-std=c99", "-fPIC", "-c", package / "provider.c", "-o", obj)
            run("ar", "rcs", library, obj)
        (package / "meo.toml").write_text(
            "[package]\nname = 'lib'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{library.name}']\n", encoding="utf-8")
        (module / "main.meo").write_text(
            "module lib; " + DECL +
            'export "C" int64 run(int64 kindValue) { unsafe { '
            'own NativeResource ownerData = new NativeResource(open_resource(), release_resource); '
            f'Mixed resultValue = transform({VALUE}, kindValue); return resultValue.integerValue.toInt64(); }} }} '
            'export "C" int64 count() { unsafe { return releases(); } }', encoding="utf-8")
        bundle = Path(run(compiler, "build", cwd=package).stdout.strip())
        library = bundle / ("lib.dll" if os.name == "nt" else
                            "liblib.dylib" if sys.platform == "darwin" else "liblib.so")
        run(sys.executable, Path(__file__).resolve(), "--consumer", library)
        print("PASS native struct by-value calls")


def consumer(path):
    lib = ctypes.CDLL(str(path))
    create, destroy = lib.meo_p3_lib_context_create, lib.meo_p3_lib_context_destroy
    call, count = lib.meo_p3_lib_run, lib.meo_p3_lib_count
    create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
    destroy.argtypes = [ctypes.c_void_p]
    call.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.POINTER(ctypes.c_int64)]
    count.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    control = ctypes.c_void_p()
    if create(ctypes.byref(control)):
        raise RuntimeError("context creation failed")
    result = ctypes.c_int64(123)
    if call(control, 0, ctypes.byref(result)) or result.value != 20:
        raise RuntimeError("valid struct result failed in exported function")
    for kind in (1, 2, 3):
        context, result = ctypes.c_void_p(), ctypes.c_int64(123)
        if create(ctypes.byref(context)) or call(context, kind, ctypes.byref(result)) != 7:
            raise RuntimeError("invalid struct result did not return MEO_FATAL")
        if result.value != 123 or count(control, ctypes.byref(result)) or result.value != kind + 1:
            raise RuntimeError("fatal result or native resource cleanup incorrect")
        result.value = 123
        if call(context, kind, ctypes.byref(result)) != 4 or result.value != 123:
            raise RuntimeError("fatal context was not poisoned")
        if destroy(context):
            raise RuntimeError("context destruction failed")
    if destroy(control):
        raise RuntimeError("control context destruction failed")


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "--consumer":
        consumer(Path(sys.argv[2]))
    else:
        main()
