#!/usr/bin/env python3
"""Exercise call-scoped native struct pointers and header checks."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import shutil
import struct
import subprocess
import sys
import tempfile


DECLARATIONS = "import std.console { print }; " + """\
extern "C" struct CPoint {
    c_int xValue as "x";
    int64 yValue as "y";
}
extern "C" struct CMeasure {
    int64 serialValue as "serial";
    float64 fraction as "fraction";
}
extern "C" c_int point_read(c_in CPoint pointValue);
extern "C" void point_update(c_inout CPoint pointValue, c_in CPoint aliasValue);
extern "C" c_int point_increment(c_inout CPoint pointValue);
extern "C" c_int point_order(c_in CPoint pointValue, c_int numberValue);
extern "C" void measure_bridge(c_in CMeasure inputValue, c_inout CMeasure outputValue);
"""
HEADER = """\
#include <stdint.h>
struct CPoint { int x; int64_t y; };
struct CMeasure { int64_t serial; double fraction; };
int point_read(const struct CPoint *);
void point_update(struct CPoint *, const struct CPoint *);
int point_increment(struct CPoint *);
int point_order(const struct CPoint *, int);
struct CMeasure measure_by_value(struct CMeasure);
void measure_bridge(const struct CMeasure *, struct CMeasure *);
"""
PROVIDER = """\
#include "api.h"
int point_read(const struct CPoint *point) { return point->x; }
void point_update(struct CPoint *point, const struct CPoint *alias) {
    point->x += 2;
    point->y = alias->x;
}
int point_increment(struct CPoint *point) { return ++point->x; }
int point_order(const struct CPoint *point, int number) { return point->x + number; }
struct CMeasure measure_by_value(struct CMeasure value) {
    value.serial += 3;
    value.fraction += 0.5;
    return value;
}
"""
BRIDGE = """\
#include "api.h"
void measure_bridge(const struct CMeasure *input, struct CMeasure *output) {
    *output = measure_by_value(*input);
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--provider-cc", type=Path)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    provider_cc = args.provider_cc.resolve() if args.provider_cc else cc
    provider_flags = []
    if os.name == "nt":
        if not args.provider_cc:
            provider_cc = compiler.parent / "llvm" / "bin" / "clang.exe"
        provider_flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                          f"--sysroot={compiler.parent / 'mingw'}",
                          f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                          "-rtlib=libgcc", "-static"]
    with tempfile.TemporaryDirectory(prefix="meo-native-struct-") as directory:
        root = Path(directory)
        header_dir = root / "headers café"
        header_dir.mkdir()
        source, header, generated = root / "program.meo", header_dir / "api.h", root / "program.c"
        provider, obj, archive = root / "provider.c", root / "provider.o", root / "provider.a"
        bridge, bridge_obj = root / "bridge.c", root / "bridge.o"
        executable = root / ("program.exe" if os.name == "nt" else "program")
        env = dict(os.environ, TMPDIR=str(root), TMP=str(root), TEMP=str(root))

        def run(*command, success=True, contains=None, cwd=root, status=None):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=env, text=True,
                                    capture_output=True, timeout=120)
            text = result.stdout + result.stderr
            if ((status is not None and result.returncode != status) or
                (status is None and (result.returncode == 0) != success) or
                (contains and contains not in text)):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if command[0] == compiler and list(root.glob("vcs*.tmp")):
                raise RuntimeError("native struct validation left a temporary staging file")
            return text

        header.write_text(HEADER, encoding="utf-8")
        provider.write_text(PROVIDER, encoding="utf-8")
        bridge.write_text(BRIDGE, encoding="utf-8")
        source.write_text(DECLARATIONS + """\
void main() {
    CPoint pointValue = CPoint(40, 100);
    unsafe {
        point_update(pointValue, pointValue);
        print(point_read(pointValue));
    }
    print(pointValue.yValue);
    pointValue.xValue = -7;
    unsafe { print(point_read(pointValue)); }
    unsafe { print(point_order(pointValue, point_increment(pointValue))); }
    print(pointValue == CPoint(-6, 42));
    CPoint defaultValue;
    print(defaultValue == CPoint(0, 0));
    CMeasure measure = CMeasure(100, 1.0);
    CMeasure resultValue;
    unsafe { measure_bridge(measure, resultValue); }
    print(resultValue == CMeasure(103, 1.5));
    unsafe { measure_bridge(measure, measure); }
    print(measure == CMeasure(103, 1.5));
}
""", encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", header, source, generated)
        run(provider_cc, *provider_flags, "-std=c99", "-I", header_dir, "-c", "-o", obj, provider)
        run(provider_cc, *provider_flags, "-std=c99", "-I", header_dir, "-c", "-o", bridge_obj, bridge)
        generated_cc, generated_flags = cc, []
        generated_obj, generated_bridge = obj, bridge_obj
        if os.name == "nt":
            generated_cc = compiler.parent / "llvm" / "bin" / "clang.exe"
            generated_flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                               f"--sysroot={compiler.parent / 'mingw'}",
                               f"--ld-path={compiler.parent / 'llvm' / 'bin' / 'ld.lld.exe'}",
                               "-rtlib=libgcc", "-static"]
            generated_obj, generated_bridge = root / "clang-provider.o", root / "clang-bridge.o"
            run(generated_cc, *generated_flags, "-std=c99", "-I", header_dir, "-c", "-o", generated_obj, provider)
            run(generated_cc, *generated_flags, "-std=c99", "-I", header_dir, "-c", "-o", generated_bridge, bridge)
        command = [generated_cc, *generated_flags, "-std=c99", "-I", root, "-o", executable,
                   generated, generated_obj, generated_bridge]
        if os.name != "nt":
            command.append("-lm")
        run(*command)
        expected = "42\n42\n-7\n-12\ntrue\ntrue\ntrue\ntrue"
        if run(executable).strip() != expected:
            raise RuntimeError("native struct mutation or aliasing produced the wrong result")
        if os.name == "nt":
            members = ((obj.read_bytes(), ("point_read", "point_update", "point_increment",
                                           "point_order", "measure_by_value")),
                       (bridge_obj.read_bytes(), ("measure_bridge",)))

            def ar_member(name, content):
                header = (f"{name:<16}{0:<12}{0:<6}{0:<6}{0o100644:<8o}{len(content):<10}`\n").encode("ascii")
                if len(header) != 60:
                    raise RuntimeError("Invalid generated COFF archive member header")
                return header + content + (b"\n" if len(content) & 1 else b"")

            index_names = [(symbol, member_index) for member_index, (_, names) in enumerate(members)
                           for symbol in names]
            index_names.sort()
            index = bytearray(struct.pack(">I", len(index_names)) + bytes(
                4 * len(index_names)) + b"".join(name.encode("ascii") + b"\0" for name, _ in index_names)
            )
            first = 8 + len(ar_member("/", index))
            offsets = [first]
            offsets.append(first + len(ar_member("provider.o/", members[0][0])))
            for index_number, (_, member_index) in enumerate(index_names):
                struct.pack_into(">I", index, 4 + index_number * 4, offsets[member_index])
            archive.write_bytes(b"!<arch>\n" + ar_member("/", index) +
                                ar_member("provider.o/", members[0][0]) +
                                ar_member("bridge.o/", members[1][0]))
        elif sys.platform == "darwin":
            archive = root / "provider.dylib"
            run(provider_cc, "-dynamiclib", "-install_name", archive, "-o", archive, obj, bridge_obj)
        else:
            archiver = [shutil.which("ar"), "rcs"]
            if not archiver[0]:
                raise RuntimeError("ar is required for native struct executable tests")
            run(*archiver, archive, obj, bridge_obj)
        run(compiler, "--c-header", header, "--native-lib", archive, source)
        if run(executable).strip() != expected:
            raise RuntimeError("native struct source build produced the wrong result")
        for name, kind in (("app", "application"), ("lib", "library")):
            package = root / name
            module = package / "src" / name
            module.mkdir(parents=True)
            shutil.copyfile(header, package / "api.h")
            native_library = package / ("provider.dylib" if sys.platform == "darwin" else "provider.a")
            if sys.platform == "darwin":
                # The absolute install name lets both the application and ctypes
                # load the provider without a dyld environment override.
                run(provider_cc, "-dynamiclib", "-install_name", native_library,
                    "-o", native_library, obj, bridge_obj)
            else:
                shutil.copyfile(archive, native_library)
            (package / "meo.toml").write_text(
                f"[package]\nname = '{name}'\nkind = '{kind}'\n"
                f"[native]\nheaders = ['api.h']\nlibraries = ['{native_library.name}']\n", encoding="utf-8")
            if kind == "application":
                program = ("module app; import std.process as process;\n" +
                           source.read_text(encoding="utf-8").replace(
                               "void main() {", "void main() { print(process.argumentCount());", 1))
            else:
                program = ("module lib; " + DECLARATIONS +
                           'export "C" int64 value() { CPoint pointValue = CPoint(40, 0); '
                           "unsafe { point_update(pointValue, pointValue); } return pointValue.yValue; }")
            (module / "main.meo").write_text(program, encoding="utf-8")
            run(compiler, "build", cwd=package)
            if kind == "application":
                app = package / "build" / ("app.exe" if os.name == "nt" else "app")
                package_expected = "0\n" + expected
                if run(app).strip() != package_expected:
                    raise RuntimeError("native struct application package produced the wrong result")
            else:
                bundles = list((package / "build").glob("*.meolib"))
                if len(bundles) != 1:
                    raise RuntimeError("native struct library bundle was not created")
                library = bundles[0] / ("lib.dll" if os.name == "nt" else
                                        "liblib.dylib" if sys.platform == "darwin" else "liblib.so")
                check = """\
import ctypes, sys
lib = ctypes.CDLL(sys.argv[1])
context = ctypes.c_void_p()
value = ctypes.c_int64()
if lib.meo_p3_lib_context_create(ctypes.byref(context)): sys.exit(1)
if lib.meo_p3_lib_value(context, ctypes.byref(value)) or value.value != 42: sys.exit(2)
if lib.meo_p3_lib_context_destroy(context): sys.exit(3)
"""
                run(sys.executable, "-c", check, library)

        for invalid in (
            HEADER.replace("int x;", "float x;"),
            HEADER.replace("int x;", "int z;"),
            HEADER.replace("int x; int64_t y;", "int64_t y; int x;"),
            HEADER.replace("const struct CPoint *);", "struct CPoint *);", 1),
            HEADER.replace("struct CPoint {", "struct __attribute__((packed)) CPoint {"),
            HEADER.replace("struct CPoint { int x; int64_t y; };",
                           "#pragma pack(push, 1)\nstruct CPoint { int x; int64_t y; };\n#pragma pack(pop)"),
        ):
            header.write_text(invalid, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", header, source, generated,
                success=False, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("invalid native struct header modified output")
        header.write_text(HEADER, encoding="utf-8")
        generated.write_text("preserved", encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", header_dir / "missing.h", source, generated,
            success=False, contains="could not read supplied C header")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("missing native struct header modified output")
        for statement in (
            "CPoint pointValue = CPoint(2147483648, 0);",
            "CPoint pointValue = CPoint(0, 0); pointValue.xValue = -2147483649;",
            "own Holder holder = new Holder(); holder.pointValue.xValue = 2147483648;",
        ):
            source.write_text(DECLARATIONS + "class Holder { CPoint pointValue; } "
                              "void main() { own NativeBuffer buffer = new NativeBuffer(3); "
                              + statement + " }", encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", header, source, generated)
            allocation_probe = TESTS / "memory/allocations/providers/allocation_probe.c"
            probe = root / ("probe.exe" if os.name == "nt" else "probe")
            probe_command = [generated_cc, *generated_flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                             "-o", probe, allocation_probe, generated_obj]
            if os.name != "nt":
                probe_command.append("-lm")
            run(*probe_command)
            run(probe, status=1, contains="c_int field out of range")

        for program, diagnostic in (
            (DECLARATIONS + "void main() { unsafe { point_read(CPoint(1, 2)); } }",
             "requires a matching non-null local"),
            (DECLARATIONS + "void main() { unsafe { point_read(null); } }",
             "requires a matching non-null local"),
            (DECLARATIONS + "void main() { CPoint? pointValue = null; unsafe { point_read(pointValue); } }",
             "requires a matching non-null local"),
            (DECLARATIONS.replace('int64 yValue as "y";', 'int64 yValue as "x";') + "void main() {}",
             "duplicate C struct field"),
            (DECLARATIONS.replace('c_int xValue as "x";', 'c_int xValue as "1x";') + "void main() {}",
             "portable C identifier"),
            ('enum Point { Origin } extern "C" void f(c_in Point pointValue); void main() {}',
             "requires a C struct type"),
            ('extern "C" struct CPoint { c_int xValue as "x"; int64 yValue as "y"; } '
             'export "C" CPoint point_make() { return CPoint(1, 2); } void main() {}',
             "C export result struct 'CPoint' must be non-empty and contain only supported values"),
            ('extern "C" struct CPoint { c_int xValue as "x"; int64 yValue as "y"; } '
             'export "C" void point_value(CPoint pointValue) {} void main() {}',
             "C export parameter struct 'CPoint' must be non-empty and contain only supported values"),
        ):
            source.write_text(program, encoding="utf-8")
            run(compiler, "--emit-c", "--c-header", header, source, generated,
                success=False, contains=diagnostic)
        source.write_text('extern "C" struct CPoint { c_int xValue as "x"; int64 yValue as "y"; } '
                          'void main() {}', encoding="utf-8")
        run(compiler, "--emit-c", source, generated, success=False, contains="require at least one --c-header")
        run(compiler, "--emit-c", "--c-header", header, source, generated)
        print("PASS scoped native structs")


if __name__ == "__main__":
    main()
