#!/usr/bin/env python3
"""Exercise header-backed char4 fields, mutable borrows, and fatal cleanup."""

import argparse
import ctypes
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from test_support import build_windows_coff_archive


DECL = '''\
extern "C" struct Letters { char4 v_first as "first"; char4 v_second as "second"; }
extern "C" c_int mutate(c_inout Letters v_one, c_inout Letters v_two,
                        c_in Letters v_alias, c_int v_kind);
extern "C" void change(c_inout Letters v_one, c_int v_kind);
extern "C" char4 change_result(c_inout Letters v_one, c_int v_kind);
extern "C" c_int read_fields(c_in Letters v_one);
extern "C" NativePtr open_resource();
extern "C" NativePtr open_mutate(c_inout Letters v_one, c_inout Letters v_two, c_int v_kind);
extern "C" void release_resource(NativePtr v_pointer);
extern "C" c_int releases();
'''
HEADER = '''\
#include <stdint.h>
struct Letters { uint32_t first; uint32_t second; };
int mutate(struct Letters *, struct Letters *, const struct Letters *, int);
void change(struct Letters *, int);
uint32_t change_result(struct Letters *, int);
int read_fields(const struct Letters *);
void *open_resource(void);
void *open_mutate(struct Letters *, struct Letters *, int);
void release_resource(void *);
int releases(void);
'''
PROVIDER = '''\
#include "api.h"
#include <stdio.h>
#include <stdlib.h>
static int count, live, registered;
static void check_resources(void) { if (live) { fputs("native resource leak\\n", stderr); _Exit(94); } }
int releases(void) { return count; }
void *open_resource(void) {
    if (!registered) { if (atexit(check_resources)) abort(); registered = 1; }
    void *p = malloc(1);
    if (!p) abort();
    ++live;
    return p;
}
void release_resource(void *p) { if (p) { if (--live < 0) abort(); ++count; free(p); } }
static uint32_t scalar(int kind) {
    return kind == 1 ? UINT32_C(0xd800) :
           kind == 2 ? UINT32_C(0x110000) : UINT32_MAX;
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
    with tempfile.TemporaryDirectory(prefix="vo4-native-char4-fields-") as directory:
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
        source, generated = root / "program.vo4", root / "program.c"
        executable = root / ("probe.exe" if os.name == "nt" else "probe")
        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        build = [cc, *flags, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", root,
                 "-o", executable, Path(__file__).parent / "allocation_probe.c", provider]
        if os.name != "nt":
            build.append("-lm")

        def emit(body):
            source.write_text(DECL + "void main() { " + body + " }\n", encoding="utf-8")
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
                result = run(executable, status=1, contains="VO4 invalid Unicode scalar from native function")
                if "UNREACHABLE" in result.stdout:
                    raise RuntimeError("invalid native field reached Vo4 code")

        for failure in range(1, 65):
            result = run(executable, failure, status=1)
            text = result.stdout + result.stderr
            if "VO4 invalid Unicode scalar from native function" in text:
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
        (package / "vo4.toml").write_text(
            "[package]\nname = 'lib'\nkind = 'library'\n"
            f"[native]\nheaders = ['api.h']\nlibraries = ['{native_library.name}']\n", encoding="utf-8")
        (module / "main.vo4").write_text(
            "module lib; " + DECL +
            'export "C" int64 run(int64 v_kind, bool v_factory) { Letters v_a; Letters v_b; '
            'unsafe { NativeResource s_owner = new NativeResource(open_resource(), release_resource); '
            'if (v_factory) { NativeResource s_other = new NativeResource('
            'open_mutate(v_a, v_b, v_kind), release_resource); } '
            'else { mutate(v_a, v_b, v_a, v_kind); } } return 99; } '
            'export "C" int64 count() { unsafe { return releases(); } }', encoding="utf-8")
        bundle = Path(run(compiler, "build", cwd=package).stdout.strip())
        library = bundle / ("lib.dll" if os.name == "nt" else
                            "liblib.dylib" if sys.platform == "darwin" else "liblib.so")
        run(sys.executable, Path(__file__).resolve(), "--consumer", library)
        print("PASS native char4 struct fields")


def consumer(path):
    lib = ctypes.CDLL(str(path))
    prefix = "vo4_p3_lib_"
    create = getattr(lib, prefix + "context_create")
    destroy = getattr(lib, prefix + "context_destroy")
    call = getattr(lib, prefix + "run")
    count = getattr(lib, prefix + "count")
    create.argtypes = [ctypes.POINTER(ctypes.c_void_p)]
    destroy.argtypes = [ctypes.c_void_p]
    call.argtypes = [ctypes.c_void_p, ctypes.c_int64, ctypes.c_uint8, ctypes.POINTER(ctypes.c_int64)]
    count.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_int64)]
    control = ctypes.c_void_p()
    if create(ctypes.byref(control)):
        raise RuntimeError("could not create library context")
    previous = 0
    for kind in (1, 2, 3):
        for factory in (0, 1):
            context, value = ctypes.c_void_p(), ctypes.c_int64(123)
            if create(ctypes.byref(context)) or call(context, kind, factory, ctypes.byref(value)) != 7:
                raise RuntimeError("invalid library field did not report VO4_FATAL")
            if value.value != 123 or count(control, ctypes.byref(value)):
                raise RuntimeError("library result was modified or count failed")
            previous += 1 + factory
            if value.value != previous:
                raise RuntimeError("native resources were not released exactly once")
            value.value = 123
            if call(context, kind, factory, ctypes.byref(value)) != 4 or value.value != 123:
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
