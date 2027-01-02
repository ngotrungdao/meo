#!/usr/bin/env python3
"""Exercise standalone library package builds and external C consumers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import ctypes
import os
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
from tests.support.test_support import build_windows_coff_archive, build_windows_executable
from tests.interop.abi.abi_v2_tests import (BASELINE, check_versions, compile_clients,
                          exercise_additive_binary_upgrade, run_clients)


FIXTURES = TESTS
ROOT = TESTS.parent


def pe_exports(path):
    data = path.read_bytes()
    u16 = lambda offset: struct.unpack_from("<H", data, offset)[0]
    u32 = lambda offset: struct.unpack_from("<I", data, offset)[0]
    pe = u32(0x3c)
    if data[pe:pe + 4] != b"PE\0\0" or u16(pe + 24) != 0x20b:
        raise RuntimeError("Expected a 64-bit PE DLL")
    sections = pe + 24 + u16(pe + 20)
    count = u16(pe + 6)

    def offset(rva):
        for i in range(count):
            section = sections + i * 40
            start, size, raw = u32(section + 12), u32(section + 16), u32(section + 20)
            if start <= rva < start + size:
                return raw + rva - start
        raise RuntimeError(f"Unmapped PE RVA: {rva}")

    exports = offset(u32(pe + 24 + 112))
    names = offset(u32(exports + 32))
    result = set()
    for i in range(u32(exports + 24)):
        start = offset(u32(names + i * 4))
        end = data.index(b"\0", start)
        result.add(data[start:end].decode("ascii"))
    return result


def elf_exports(path):
    data = path.read_bytes()
    u16 = lambda offset: struct.unpack_from("<H", data, offset)[0]
    u32 = lambda offset: struct.unpack_from("<I", data, offset)[0]
    u64 = lambda offset: struct.unpack_from("<Q", data, offset)[0]
    if data[:6] != b"\x7fELF\x02\x01":
        raise RuntimeError("Expected a 64-bit ELF library")
    sections, stride, count = u64(40), u16(58), u16(60)
    result = set()
    for i in range(count):
        section = sections + i * stride
        if u32(section + 4) != 11:
            continue
        symbols, size, entry = u64(section + 24), u64(section + 32), u64(section + 56)
        strings = sections + u32(section + 40) * stride
        string_offset = u64(strings + 24)
        for symbol in range(symbols, symbols + size, entry):
            binding, visibility = data[symbol + 4] >> 4, data[symbol + 5] & 3
            if binding not in (1, 2) or not u16(symbol + 6) or visibility in (1, 2):
                continue
            start = string_offset + u32(symbol)
            end = data.index(b"\0", start)
            result.add(data[start:end].decode("ascii"))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for external consumer probes")
    parser.add_argument("--cxx", type=Path, help="C++ compiler for external consumer probes")
    parser.add_argument("--clang", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    backend = args.cc.resolve()
    windows = os.name == "nt"
    env = dict(os.environ)
    if not windows:
        if not args.clang:
            parser.error("--clang is required on Linux")
        clang = args.clang.resolve()
        env["MEO_CLANG"] = str(clang)
    cpp_backend = (args.cxx.resolve() if args.cxx else
                   backend if windows else Path(shutil.which("g++") or clang).resolve())
    with tempfile.TemporaryDirectory(prefix="meo-library-package-") as directory:
        root = Path(directory)
        temporary = root / "temp"
        temporary.mkdir()
        if windows:
            env["TEMP"] = env["TMP"] = str(temporary)
        else:
            env["TMPDIR"] = str(temporary)

        def run(command, cwd=root, expect=0):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=env,
                                    capture_output=True, text=True, encoding="utf-8", timeout=120)
            if result.returncode != expect:
                raise RuntimeError(f"{command}: {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        def package(name, source):
            path = root / name
            module = path / "src" / name
            module.mkdir(parents=True)
            (path / "meo.toml").write_text(f"[package]\nname = '{name}'\nkind = 'library'\n",
                                           encoding="utf-8")
            (module / "lib.meo").write_text(source, encoding="utf-8")
            return path

        first = package("exports", (FIXTURES / "interop/export/runtime/c_exports.meo").read_text(encoding="utf-8"))
        second = package("second", 'module second; export "C" int64 add(int64 aValue, int64 bValue) '
                         '{ return aValue + bValue + 10; }')

        def build(path):
            result = run([compiler, "build"], cwd=path)
            bundle = Path(result.stdout.strip())
            expected_parent = path / "build"
            if not bundle.is_dir() or not bundle.parent.samefile(expected_parent):
                entries = sorted(item.name for item in expected_parent.iterdir()) if expected_parent.is_dir() else []
                raise RuntimeError(
                    f"Unexpected library bundle path: {result.stdout}{result.stderr}"
                    f"(exists={bundle.exists()}, is_dir={bundle.is_dir()}, "
                    f"parent={bundle.parent!s}, expected_parent={expected_parent!s}, "
                    f"build_entries={entries})")
            return bundle

        # Compile old clients before generating their current library; never use its header.
        baseline_objects = compile_clients(root, backend, cpp_backend, env)
        baseline_source = (BASELINE / "exports.meo").read_text(encoding="utf-8")
        baseline_package = package("baseline", "")
        # Package name is part of the frozen application contract.
        (baseline_package / "meo.toml").write_text(
            "[package]\nname = 'exports'\nkind = 'library'\n", encoding="utf-8")
        (baseline_package / "src" / "baseline").rename(baseline_package / "src" / "exports")
        (baseline_package / "src" / "exports" / "lib.meo").write_text(baseline_source, encoding="utf-8")
        baseline_bundle = build(baseline_package)
        baseline_library = baseline_bundle / ("exports.dll" if windows else "libexports.so")
        original_baseline_bytes = baseline_library.read_bytes()
        run_clients(root, baseline_objects, baseline_library, env, "windows" if windows else "linux")
        check_versions(root, backend, baseline_library, env, "windows" if windows else "linux")
        # Same ABI version and symbols, but an intentionally broken application behavior.
        changed = baseline_source.replace("return aValue + bValue;", "return aValue + bValue + 1;")
        if changed == baseline_source:
            raise RuntimeError("Baseline negative control did not alter the source")
        (baseline_package / "src" / "exports" / "lib.meo").write_text(changed, encoding="utf-8")
        bad_bundle = build(baseline_package)
        run_clients(root, baseline_objects, bad_bundle / baseline_library.name, env,
                    "windows" if windows else "linux", negative=True)
        original_exports = pe_exports(baseline_library) if windows else elf_exports(baseline_library)
        added_symbol = "meo_p7_exports_additive"
        additive_source = baseline_source + (
            '\nexport "C" int64 additive(int64 valueData) { return valueData + 77; }\n')

        def build_additive_library():
            (baseline_package / "src" / "exports" / "lib.meo").write_text(
                additive_source, encoding="utf-8")
            return build(baseline_package) / baseline_library.name

        exercise_additive_binary_upgrade(
            root, baseline_objects, baseline_library, build_additive_library, env,
            "windows" if windows else "linux", original_exports, added_symbol,
            pe_exports if windows else elf_exports)
        if baseline_library.read_bytes() != original_baseline_bytes:
            raise RuntimeError("The original ABI library changed during additive upgrade validation")

        bundle = build(first)
        if not windows:
            reference = root / "directory-mode"
            reference.mkdir()
            if stat.S_IMODE(bundle.stat().st_mode) != stat.S_IMODE(reference.stat().st_mode):
                raise RuntimeError("Published library bundle permissions do not respect umask")
        library = bundle / ("exports.dll" if windows else "libexports.so")
        header = bundle / "exports.h"
        original = library.read_bytes(), header.read_bytes()
        names = {"meo_p7_exports_" + name for name in
                 ("abi_version", "context_create", "context_destroy", "last_error", "last_error_message", "buffer_release",
                  "add", "next", "clear", "invert", "throw_error", "divide", "greet", "echo", "fail_text",
                  "transform", "two_buffers", "fail_buffer", "call_transform", "label_buffer",
                  "echo_i8", "echo_i16", "echo_i32", "echo_i64",
                  "echo_u8", "echo_u16", "echo_u32", "echo_u64",
                  "echo_char4", "char4_calls")}
        if windows:
            exported = pe_exports(library)
        else:
            exported = elf_exports(library)
        if exported != names:
            raise RuntimeError(f"Unexpected exported symbols: {exported ^ names}")

        for fixture in ("c_export_consumer.c", "c_export_threads_consumer.c"):
            executable = root / (fixture + (".exe" if windows else ".out"))
            flags = [] if windows else ["-ldl", "-pthread"]
            version = ['-DMEO_TEST_HEADER="exports.h"'] if fixture == "c_export_consumer.c" else []
            run([backend, "-std=c99", *version, "-I", bundle, "-o", executable, input_path(fixture), *flags])
            result = run([executable, library])
            if "PASS C consumer:" not in result.stdout:
                raise RuntimeError(f"Unexpected C consumer output: {result.stdout}{result.stderr}")
        if not windows:
            unload = root / "c-export-unload"
            run([backend, "-std=c99", "-o", unload,
                 FIXTURES / "interop/export/providers/c_export_unload_consumer.c", "-ldl"])
            result = run([unload, library])
            if "PASS C consumer: repeated library unload" not in result.stdout:
                raise RuntimeError(f"Unexpected unload consumer output: {result.stdout}{result.stderr}")
        version_consumer = root / ("c_export_consumer.c.exe" if windows else "c_export_consumer.c.out")
        for version in (None, 0x00010000, 0x00030000):
            fake = root / "fake.c"
            fake.write_text(
                "#include <stdint.h>\n"
                "#ifdef _WIN32\n#define EXPORT __declspec(dllexport)\n"
                "#else\n#define EXPORT __attribute__((visibility(\"default\")))\n#endif\n"
                + ("EXPORT uint32_t meo_p7_exports_abi_version(void) "
                   f"{{ return {version}u; }}\n" if version is not None
                   else "EXPORT int unrelated(void) { return 0; }\n"),
                encoding="utf-8")
            fake_library = root / ("fake.dll" if windows else "libfake.so")
            run([backend, "-std=c99", "-shared", *([] if windows else ["-fPIC"]),
                 "-o", fake_library, fake])
            result = run([version_consumer, fake_library], expect=2)
            if "missing or incompatible C ABI version" not in result.stderr:
                raise RuntimeError(f"ABI version rejection failed: {result.stderr}")
        linked = root / ("linked.exe" if windows else "linked")
        if windows:
            shutil.copyfile(library, root / library.name)
        else:
            env["LD_LIBRARY_PATH"] = os.pathsep.join(filter(None, (str(bundle), env.get("LD_LIBRARY_PATH"))))
        run([backend, "-std=c11", '-DMEO_TEST_HEADER="exports.h"', "-I", bundle,
             "-o", linked, FIXTURES / "interop/export/providers/c_export_link_consumer.c", library])
        run([linked])
        cpp_linked = root / ("cpp-linked.exe" if windows else "cpp-linked")
        run([cpp_backend, "-std=c++11", "-I", bundle, "-o", cpp_linked,
             FIXTURES / "interop/export/providers/c_export_header_cpp.cpp", library])
        run([cpp_linked])

        struct_package = package(
            "structexports",
            (FIXTURES / "interop/export/runtime/c_exports_structs.meo").read_text(encoding="utf-8"))
        struct_bundle = build(struct_package)
        struct_library = struct_bundle / ("structexports.dll" if windows else "libstructexports.so")
        generated_image = root / "generated.c"
        run([compiler, "--emit-c", struct_package / "src" / "structexports" / "lib.meo",
             generated_image])
        allocation_probe = root / ("array-allocation" + (".exe" if windows else ""))
        allocation_flags = [] if windows else ["-pthread"]
        run([backend, "-O2", "-std=c11", "-I", root, "-I", struct_bundle,
             "-I", ROOT / "runtime", "-o", allocation_probe,
             FIXTURES / "interop/export/providers/c_export_array_allocation_probe.c", *allocation_flags])
        result = run([allocation_probe])
        if "PASS typed array result allocation-failure sweep" not in result.stdout:
            raise RuntimeError(f"Unexpected array allocation probe output: {result.stdout}{result.stderr}")
        for source_name, compiler_name, standard, output_name in (
                ("c_export_struct_consumer.c", backend, "c11", "struct-consumer"),
                ("c_export_struct_consumer.cpp", cpp_backend,
                 "c++11", "struct-cpp-consumer")):
            executable = root / (output_name + (".exe" if windows else ""))
            run([compiler_name, "-std=" + standard, "-I", struct_bundle, "-o", executable,
                 input_path(source_name), struct_library])
            if windows:
                shutil.copyfile(struct_library, root / struct_library.name)
            else:
                env["LD_LIBRARY_PATH"] = os.pathsep.join(
                    filter(None, (str(struct_bundle), env.get("LD_LIBRARY_PATH"))))
            result = run([executable])
            if result.returncode:
                raise RuntimeError(f"{source_name} rejected exported C structs: {result.stderr}")
        dynamic_source = FIXTURES / "interop/export/providers/c_export_array_dynamic_consumer.c"
        dynamic_flags = [] if windows or sys.platform == "darwin" else ["-ldl"]
        dynamic_c = root / ("array-dynamic-c" + (".exe" if windows else ""))
        run([backend, "-std=c11", "-I", struct_bundle, "-o", dynamic_c,
             dynamic_source, *dynamic_flags])
        result = run([dynamic_c, struct_library])
        if "PASS C/C++ dynamic typed-array consumer" not in result.stdout:
            raise RuntimeError(f"Unexpected dynamic C consumer output: {result.stdout}{result.stderr}")
        dynamic_cpp = root / ("array-dynamic-cpp" + (".exe" if windows else ""))
        run([cpp_backend, "-x", "c++", "-std=c++11", "-I", struct_bundle,
             "-o", dynamic_cpp, dynamic_source, *dynamic_flags])
        result = run([dynamic_cpp, struct_library])
        if "PASS C/C++ dynamic typed-array consumer" not in result.stdout:
            raise RuntimeError(f"Unexpected dynamic C++ consumer output: {result.stdout}{result.stderr}")

        nested_package = package(
            "nested",
            (FIXTURES / "interop/export/runtime/c_export_nested.meo").read_text(encoding="utf-8"))
        nested_bundle = build(nested_package)
        nested_library = nested_bundle / ("nested.dll" if windows else "libnested.so")
        generated_nested = root / "generated.c"
        run([compiler, "--emit-c",
             nested_package / "src" / "nested" / "lib.meo", generated_nested])
        nested_allocation = root / ("nested-allocation" + (".exe" if windows else ""))
        nested_allocation_flags = [] if windows else ["-pthread"]
        run([backend, "-O2", "-std=c11", "-I", root, "-I", nested_bundle,
             "-I", ROOT / "runtime", "-o", nested_allocation,
             FIXTURES / "interop/export/providers/c_export_nested_allocation.c", *nested_allocation_flags])
        result = run([nested_allocation])
        if "PASS nested C array allocation-failure sweep" not in result.stdout:
            raise RuntimeError(
                f"Unexpected nested array allocation probe output: {result.stdout}{result.stderr}")
        if windows:
            shutil.copyfile(nested_library, root / nested_library.name)
        else:
            env["LD_LIBRARY_PATH"] = os.pathsep.join(
                filter(None, (str(nested_bundle), env.get("LD_LIBRARY_PATH"))))
        for source_name, compiler_name, standard, output_name in (
                ("c_export_nested_consumer.c", backend, "c11", "nested-c"),
                ("c_export_nested_consumer.cpp", cpp_backend, "c++11", "nested-cpp")):
            executable = root / (output_name + (".exe" if windows else ""))
            run([compiler_name, "-std=" + standard, "-I", nested_bundle, "-o", executable,
                 input_path(source_name), nested_library])
            run([executable])
        weak_nested = package(
            "nestedweak",
            "module nestedweak; export \"C\" int64 reject("
            "c_array weak List<weak List<int32>> rowsView) { return 0; }")
        rejection = run([compiler, "build"], cwd=weak_nested, expect=1)
        if "C array annotations require a List<T> parameter with a value element type" not in rejection.stderr:
            raise RuntimeError(f"Nested C arrays accepted non-embedded rows: {rejection.stderr}")
        print("PASS nested C array C/C++ consumers, validation and allocation sweep", flush=True)

        def check_collection_package(name):
            source = package(name, (input_path(f'c_export_{name}.meo')).read_text(encoding="utf-8"))
            bundle = build(source)
            library = bundle / (f"{name}.dll" if windows else f"lib{name}.so")
            run([compiler, "--emit-c", source / "src" / name / "lib.meo", root / "generated.c"])
            allocation = root / (name + "-allocation" + (".exe" if windows else ""))
            run([backend, "-O2", "-std=c11", "-I", root, "-I", bundle,
                 "-I", ROOT / "runtime", "-o", allocation,
                 input_path(f'c_export_{name}_allocation.c'), *nested_allocation_flags])
            run([allocation])
            if windows:
                shutil.copyfile(library, root / library.name)
            else:
                env["LD_LIBRARY_PATH"] = os.pathsep.join((str(bundle), env["LD_LIBRARY_PATH"]))
            for tool, language, standard in ((backend, "c", "c11"), (cpp_backend, "c++", "c++11")):
                executable = root / (name + "-" + standard + (".exe" if windows else ""))
                run([tool, "-std=" + standard, "-I", bundle, "-o", executable,
                     "-x", language, input_path(f'c_export_{name}_consumer.c'), "-x", "none", library])
                run([executable])
            print(f"PASS C/C++ mixed collection {name} and allocation sweep", flush=True)

        check_collection_package("inputs")
        check_collection_package("outputs")
        check_collection_package("box")
        check_collection_package("values")
        check_collection_package("opt")
        check_collection_package("edit")
        for name, shape, error in (
                ("nullmutable", "c_array_inout List<embed List<string?>>", "nullable value types were removed"),
                ("identity", "c_array Set<embed List<int32>>", "hashable values"),
                ("mapout", "c_array_out Map<embed List<int32>, int32>", "hashable values"),
                ("setmutable", "c_array_inout Set<string>", "does not yet support string elements")):
            mode, collection = shape.split(" ", 1)
            rejected = package(name, f'module {name}; export "C" void reject({mode} weak {collection} itemsView) {{}}')
            diagnostic = run([compiler, "build"], cwd=rejected, expect=1).stderr
            if error not in diagnostic:
                raise RuntimeError(f"Missing rejection for {shape}: {diagnostic}")

        collision = package("collision", '''module collision;
import alpha;
import beta;
record Mixed { float32 fraction; int32 countValue; }
export "C" Mixed identity(Mixed valueData) { return valueData; }
export "C" int32 struct_Mixed() { return 42; }
export "C" Mixed valid_Mixed(Mixed valueData) { return valueData; }
export "C" Mixed to_internal_Mixed(Mixed valueData) { return valueData; }
export "C" Mixed to_public_Mixed(Mixed valueData) { return valueData; }
export "C" alpha.Mixed alpha_identity(alpha.Mixed valueData) { return valueData; }
export "C" beta.Mixed beta_identity(beta.Mixed valueData) { return valueData; }
''')
        for module, field in (("alpha", "aValue"), ("beta", "bValue")):
            directory = collision / "src" / module
            directory.mkdir()
            (directory / "lib.meo").write_text(
                f"module {module}; public record Mixed {{ int32 {field}; }}",
                encoding="utf-8")
        collision_bundle = build(collision)
        collision_library = collision_bundle / ("collision.dll" if windows else "libcollision.so")
        collision_source = root / "collision.c"
        collision_source.write_text('''#include "collision.h"
int main(void) {
    meo_context *context = 0;
    meo_t636f6c6c6973696f6e_m636f6c6c6973696f6e_s4d69786564 value = {1.5f, 17}, result = {0};
    meo_t636f6c6c6973696f6e_m616c706861_s4d69786564 a = {7}, ar = {0};
    meo_t636f6c6c6973696f6e_m62657461_s4d69786564 b = {8}, br = {0};
    int32_t number = 0;
    if (meo_p9_collision_context_create(&context) ||
        meo_p9_collision_identity(context, value, &result) ||
        meo_p9_collision_struct_Mixed(context, &number) || number != 42 ||
        meo_p9_collision_alpha_identity(context, a, &ar) || ar.aValue != 7 ||
        meo_p9_collision_beta_identity(context, b, &br) || br.bValue != 8 ||
        meo_p9_collision_valid_Mixed(context, value, &result) ||
        meo_p9_collision_to_internal_Mixed(context, result, &result) ||
        meo_p9_collision_to_public_Mixed(context, result, &result) ||
        result.fraction != 1.5f || result.countValue != 17 ||
        meo_p9_collision_context_destroy(context)) return 1;
    return 0;
}
''', encoding="utf-8")
        if windows:
            shutil.copyfile(collision_library, root / collision_library.name)
        else:
            env["LD_LIBRARY_PATH"] = os.pathsep.join(
                filter(None, (str(collision_bundle), env.get("LD_LIBRARY_PATH"))))
        for cc, standard, language in ((backend, "c11", "c"),
                                       (cpp_backend, "c++11", "c++")):
            executable = root / ("collision-" + language.replace("+", "p") +
                                 (".exe" if windows else ""))
            run([cc, "-x", language, "-std=" + standard, "-I", collision_bundle,
                 "-x", language, collision_source, "-x", "none", collision_library,
                 "-o", executable])
            run([executable])

        # Native C identifiers are not reserved for generated private names.
        native_names = package("pkg", '''module pkg;
record Box { int32 valueData; }
extern "C" int32 meo_t706b67_m706b67_s426f78();
extern "C" int32 meo_t706b67_m706b67_s426f78_();
extern "C" int32 meo_f_312e706b672e757064617465_1_inout();
extern "C" int32 meo_f_312e706b672e757064617465_1_inout_();
extern "C" int32 meo_v_765f626f78();
export "C" int32 update(c_inout Box boxValue) {
    unsafe {
        boxValue.valueData = boxValue.valueData + meo_t706b67_m706b67_s426f78()
            + meo_t706b67_m706b67_s426f78_()
            + meo_f_312e706b672e757064617465_1_inout()
            + meo_f_312e706b672e757064617465_1_inout_() + meo_v_765f626f78();
    }
    return boxValue.valueData;
}
''')
        native_dir = native_names / "native"
        native_dir.mkdir()
        symbols = ("meo_t706b67_m706b67_s426f78", "meo_t706b67_m706b67_s426f78_",
                   "meo_f_312e706b672e757064617465_1_inout",
                   "meo_f_312e706b672e757064617465_1_inout_", "meo_v_765f626f78")
        (native_dir / "api.h").write_text(
            "#include <stdint.h>\n" + "".join(f"int32_t {s}(void);\n" for s in symbols),
            encoding="utf-8")
        provider = native_dir / "provider.c"
        provider.write_text("#include <stdint.h>\n" +
                            "".join(f"int32_t {s}(void) {{ return 1; }}\n" for s in symbols),
                            encoding="utf-8")
        archive = native_dir / "provider.a"
        if windows:
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            obj = native_dir / "provider.o"
            run([backend, "-std=c99", "-fPIC", "-c", provider, "-o", obj])
            run(["ar", "rcs", archive, obj])
        with (native_names / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write("[native]\nheaders = ['native/api.h']\nlibraries = ['native/provider.a']\n")
        native_bundle = build(native_names)
        native_library = native_bundle / ("pkg.dll" if windows else "libpkg.so")
        native_consumer = root / "native-name-consumer.c"
        native_consumer.write_text('''#include "pkg.h"
int main(void) {
    meo_context *context = 0;
    meo_t706b67_m706b67_s426f78 box = {3};
    int32_t result = 0;
    if (meo_p3_pkg_context_create(&context) ||
        meo_p3_pkg_update(context, &box, &result) ||
        result != 8 || box.valueData != 8 ||
        meo_p3_pkg_context_destroy(context)) return 1;
    return 0;
}
''', encoding="utf-8")
        if windows:
            shutil.copyfile(native_library, root / native_library.name)
        else:
            env["LD_LIBRARY_PATH"] = os.pathsep.join(
                filter(None, (str(native_bundle), env.get("LD_LIBRARY_PATH"))))
        executable = root / ("native-name-consumer.exe" if windows else "native-name-consumer")
        run([backend, "-std=c11", "-I", native_bundle, native_consumer, native_library,
             "-o", executable])
        run([executable])

        other = build(second)
        other_library = other / ("second.dll" if windows else "libsecond.so")
        if windows:
            shutil.copyfile(other_library, root / other_library.name)
        else:
            env["LD_LIBRARY_PATH"] = str(other) + os.pathsep + env["LD_LIBRARY_PATH"]
        pair = root / "pair.c"
        pair.write_text('''#include "exports.h"
#include "second.h"
int main(void) {
    meo_context *a = 0, *b = 0;
    int64_t value = 0;
    if (meo_p7_exports_context_create(&a) || meo_p6_second_context_create(&b) ||
        meo_p7_exports_add(a, 1, 2, &value) || value != 3 ||
        meo_p6_second_add(b, 1, 2, &value) || value != 13 ||
        meo_p6_second_add(a, 1, 2, &value) != MEO_INVALID_ARGUMENT || value != 13 ||
        meo_p7_exports_context_destroy(a) || meo_p6_second_context_destroy(b))
        return 1;
    return 0;
}
''', encoding="utf-8")
        run([backend, "-std=c99", "-I", bundle, "-I", other, "-o", linked, pair, library, other_library])
        run([linked])
        incompatible = root / "incompatible.h"
        incompatible.write_text(
            (other / "second.h").read_text(encoding="utf-8")
            .replace("MEO_ABI_VERSION_MAJOR != 2", "MEO_ABI_VERSION_MAJOR != 1")
            .replace("#define MEO_ABI_VERSION_MAJOR 2", "#define MEO_ABI_VERSION_MAJOR 1"),
            encoding="utf-8")
        for first_header, second_header in (("exports.h", "incompatible.h"),
                                             ("incompatible.h", "exports.h")):
            pair.write_text(f'#include "{first_header}"\n#include "{second_header}"\n'
                            'int main(void) { return 0; }\n', encoding="utf-8")
            result = run([backend, "-std=c99", "-I", bundle, "-I", root, "-c", pair,
                          "-o", root / "pair.o"], expect=1)
            if "Incompatible Meo C ABI headers" not in result.stderr:
                raise RuntimeError(f"Conflicting C ABI headers were not rejected: {result.stderr}")

        dependency = package("dep", 'module dep; public export "C" int64 internal() { return 7; }')
        scoped = package("scoped", 'module scoped; import dep; export "C" int64 value() '
                         '{ return dep.internal(); }')
        with (scoped / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write("[dependencies]\ndep = { path = '../dep' }\n")
        scoped_bundle = build(scoped)
        scoped_library = scoped_bundle / ("scoped.dll" if windows else "libscoped.so")
        scoped_names = pe_exports(scoped_library) if windows else elf_exports(scoped_library)
        if scoped_names != {"meo_p6_scoped_abi_version", "meo_p6_scoped_context_create", "meo_p6_scoped_context_destroy",
                            "meo_p6_scoped_last_error", "meo_p6_scoped_last_error_message", "meo_p6_scoped_buffer_release",
                            "meo_p6_scoped_value"}:
            raise RuntimeError(f"Dependency exports leaked into the library ABI: {scoped_names}")
        unicode = package("mèo_test", 'module mèo_test; export "C" int64 value() { return 7; }')
        unicode_bundle = build(unicode)
        unicode_library = unicode_bundle / ("mèo_test.dll" if windows else "libmèo_test.so")
        unicode_names = pe_exports(unicode_library) if windows else elf_exports(unicode_library)
        if unicode_names != {"meo_p9_m_c3_a8o_5ftest_abi_version", "meo_p9_m_c3_a8o_5ftest_context_create",
                             "meo_p9_m_c3_a8o_5ftest_context_destroy",
                             "meo_p9_m_c3_a8o_5ftest_last_error",
                             "meo_p9_m_c3_a8o_5ftest_last_error_message",
                             "meo_p9_m_c3_a8o_5ftest_buffer_release",
                             "meo_p9_m_c3_a8o_5ftest_value"}:
            raise RuntimeError(f"Unexpected encoded Unicode library symbols: {unicode_names}")
        if windows:
            unicode_consumer = root / "unicode-consumer.c"
            unicode_executable = root / "unicode-consumer.exe"
            unicode_consumer.write_text(
                '#include "mèo_test.h"\n'
                'int main(void) { return meo_p9_m_c3_a8o_5ftest_abi_version() == 0; }\n',
                encoding="utf-8")
            build_windows_executable(compiler, unicode_executable,
                                     [unicode_consumer, unicode_library], root,
                                     include_dirs=[unicode_bundle])
            shutil.copyfile(unicode_library, root / unicode_library.name)
            run([unicode_executable])
            unsupported_name = "猫_test"
            try:
                codepage = "cp" + str(ctypes.windll.kernel32.GetACP())
                representable_name = unsupported_name.encode(codepage).decode(codepage) == unsupported_name
            except UnicodeError:
                representable_name = False
            if not representable_name:
                unsupported = package(unsupported_name,
                                      f'module {unsupported_name}; export "C" int64 value() {{ return 7; }}')
                result = run([compiler, "build"], cwd=unsupported, expect=1)
                if "cannot be represented in the active Windows code page" not in result.stderr:
                    raise RuntimeError(f"Unrepresentable DLL name was not rejected: {result.stderr}")
                output = unsupported / "build"
                if output.exists() and any(output.iterdir()):
                    raise RuntimeError("Rejected Unicode DLL name left a partial library bundle")

        replacement = build(first)
        if replacement == bundle or (library.read_bytes(), header.read_bytes()) != original:
            raise RuntimeError("Rebuilding changed an existing library bundle")
        if windows:
            previous_env = dict(env)
            for key in list(env):
                if key.upper() == "SYSTEMROOT":
                    del env[key]
            try:
                result = run([compiler, "build"], cwd=first, expect=1)
            finally:
                env.clear()
                env.update(previous_env)
            if ("could not prepare isolated Clang environment" not in result.stderr or
                    (library.read_bytes(), header.read_bytes()) != original or
                    list((first / "build").glob("meo-*")) or list(temporary.iterdir())):
                raise RuntimeError(f"Clang library failure did not preserve outputs and clean staging: {result.stderr}")
            broken = root / "broken"
            broken.mkdir()
            broken_compiler = broken / compiler.name
            shutil.copyfile(compiler, broken_compiler)
        else:
            broken_compiler = compiler
            env["MEO_CLANG"] = str(root / "missing-backend")
        result = run([broken_compiler, "build"], cwd=first, expect=1)
        if not windows:
            env["MEO_CLANG"] = str(clang)
        if "previous bundles preserved" not in result.stderr or (library.read_bytes(), header.read_bytes()) != original:
            raise RuntimeError("Backend failure did not preserve the previous library bundle")
        if list(temporary.iterdir()):
            raise RuntimeError("Backend failure left temporary files")
        if not windows:
            malformed = root / "malformed-backend"
            malformed.write_text(f'''#!{sys.executable}
import pathlib, struct, subprocess, sys
args = sys.argv[1:]
status = subprocess.call([{str(clang)!r}, *args])
if status:
    sys.exit(status)
path = pathlib.Path(args[args.index("-o") + 1])
data = bytearray(path.read_bytes())
u16 = lambda p: struct.unpack_from("<H", data, p)[0]
u32 = lambda p: struct.unpack_from("<I", data, p)[0]
u64 = lambda p: struct.unpack_from("<Q", data, p)[0]
sections, stride, count = u64(40), u16(58), u16(60)
for index in range(count):
    section = sections + index * stride
    if u32(section + 4) == 11:
        symbols, size, entry = u64(section + 24), u64(section + 32), u64(section + 56)
        struct.pack_into("<I", data, symbols + size - entry, 0xffffffff)
        path.write_bytes(data)
        sys.exit(0)
sys.exit(1)
''', encoding="utf-8")
            malformed.chmod(0o755)
            env["MEO_CLANG"] = str(malformed)
            result = run([compiler, "build"], cwd=first, expect=1)
            env["MEO_CLANG"] = str(clang)
            if "cannot isolate shared library symbols" not in result.stderr or (
                    library.read_bytes(), header.read_bytes()) != original:
                raise RuntimeError("Malformed backend output was published or replaced an earlier bundle")
        source = first / "src" / "exports" / "lib.meo"
        source.write_text("module exports; invalid;", encoding="utf-8")
        result = run([compiler, "build"], cwd=first, expect=1)
        if "previous bundles preserved" not in result.stderr or (library.read_bytes(), header.read_bytes()) != original:
            raise RuntimeError("Failed build did not preserve the previous library bundle")
        hidden = [path for path in (first / "build").glob(".meo-library-*")
                  if path not in (bundle, replacement)]
        if hidden or list((first / "build").glob("vol*.tmp")) or list((first / "build").glob("meo-*")):
            raise RuntimeError("Failed build left a staged library directory")

        for declaration, diagnostic in (
            ('public record Orphan { int32 valueData; } '
             'export "C" int32 localUse() { Orphan itemValue = Orphan(1); return itemValue.valueData; }',
             "record 'Orphan' must be used by a channel, C export or c_reply text row"),
            ('record Record<T : value> { T itemValue; } export "C" void ok() {}',
             "records cannot be generic"),
            ('export "C" NativePtr bad() { return null; }', "C export result must be"),
            ('export "C" int64 bad(NativePtr valueData) { return 1; }', "C export parameters must be"),
            ('export "C" uint64? bad() { return null; }', "nullable value types were removed"),
            ('export "C" void bad(bool? valueData) {}', "nullable value types were removed"),
            ('export "C" void bad(c_in int32 valueData) {}', "C export c_in parameter requires"),
            ('export "C" void bad(c_inout int32 valueData) {}', "C export c_inout parameter requires"),
            ('record Record { string textValue2; } export "C" void bad(c_inout Record itemValue) {}',
             "C export parameter struct 'Record'"),
            ('record Record { string textValue2; } export "C" void bad(c_array_inout weak List<Record> itemsView) {}',
             "C export array element struct 'Record'"),
            ('class Owner {} record Record { weak Owner ownerView; } export "C" void bad(c_array_out weak List<Record> itemsView) {}',
             "no weak references"),
            ('record Node { embed List<Node> itemsChild; } export "C" void bad(Node nodeValue) {}',
             "recursive C export collection"),
            ('class Owner {} record Record { embed List<weak Owner> itemsChild; } '
             'export "C" void bad(Record itemValue) {}', "only value or embedded collection elements"),
            ('class Owner {} record Record { embed List<embed Owner> itemsChild; } '
             'export "C" void bad(Record itemValue) {}', "only value or embedded collection elements"),
            ('export "C" char4? bad() { return null; }', "nullable value types were removed"),
            ('export "C" int64 context_create() { return 1; }', "reserved C export name"),
            ('export "C" int64 abi_version() { return 1; }', "reserved C export name"),
            ('export "C" int64 last_error_message() { return 1; }', "reserved C export name"),
            ('export "C" void bad(weak NativeBuffer bufferView) {}', "requires 'own'"),
        ):
            source.write_text("module exports; " + declaration, encoding="utf-8")
            result = run([compiler, "build"], cwd=first, expect=1)
            if diagnostic not in result.stderr or (library.read_bytes(), header.read_bytes()) != original:
                raise RuntimeError(f"Incorrect C export rejection: {result.stderr}")
        source.write_text(
            'module exports; class Owner {} record Managed { string textValue2; weak Owner ownerView; } '
            'export "C" Managed bad(Managed valueData) { return valueData; }',
            encoding="utf-8")
        result = run([compiler, "build"], cwd=first, expect=1)
        if ("no weak references" not in result.stderr or
                (library.read_bytes(), header.read_bytes()) != original):
            raise RuntimeError(f"Weak C export struct was not rejected safely: {result.stderr}")
        source.write_text(
            'module exports; record Empty {} '
            'export "C" Empty bad(Empty valueData) { return valueData; }',
            encoding="utf-8")
        result = run([compiler, "build"], cwd=first, expect=1)
        if ("C export result struct 'Empty' must be non-empty" not in result.stderr or
                (library.read_bytes(), header.read_bytes()) != original):
            raise RuntimeError(f"Empty C export struct was not rejected safely: {result.stderr}")
        source.write_text((FIXTURES / "interop/export/runtime/c_exports.meo").read_text(encoding="utf-8"), encoding="utf-8")
        native = first / "native"
        native.mkdir()
        (native / "api.h").write_text("int native(void);\n", encoding="utf-8")
        with (first / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write("[native]\nheaders = ['native/api.h']\n")
        build(first)
        (native / "api.h").write_text(
            "#include <stdint.h>\nint64_t native(int64_t);\n"
            "void *native_open(void);\nvoid native_release(void *);\nint64_t native_live(void);\n"
            "int64_t native_releases(void);\nint64_t native_bad_calls(void);\n"
            "uint32_t native_bad_char4(int64_t, int *);\n"
            "struct Leaf { uint32_t ch; const char *text; };\n"
            "struct Record { struct Leaf leaf; };\n"
            "struct Record *record_open(void);\n"
            "struct Record *record_bad(struct Record *, int64_t);\n"
            "void record_close(struct Record *);\n",
            encoding="utf-8")
        provider = native / "provider.c"
        provider.write_text("#include <stdint.h>\n#include <stdlib.h>\n"
                            "#ifdef _WIN32\n#define EXPORT __declspec(dllexport)\n"
                            "#else\n#define EXPORT __attribute__((visibility(\"default\")))\n#endif\n"
                            "static int64_t live, releases, bad_calls;\n"
                            "EXPORT int64_t native(int64_t x) { return x + 1; }\n"
                            "EXPORT void *native_open(void) { void *p = malloc(1); if (!p) abort(); ++live; return p; }\n"
                            "EXPORT void native_release(void *p) { if (p) { --live; ++releases; free(p); } }\n"
                            "EXPORT int64_t native_live(void) { return live; }\n"
                            "EXPORT int64_t native_releases(void) { return releases; }\n"
                            "EXPORT int64_t native_bad_calls(void) { return bad_calls; }\n"
                            "EXPORT uint32_t native_bad_char4(int64_t x, int *a) "
                            "{ if (live != 1 || !a || a[0] != 3) abort(); a[0] = 4; ++bad_calls; "
                            "return x ? UINT32_C(0x110000) : UINT32_C(0xd800); }\n"
                            "struct Leaf { uint32_t ch; const char *text; };\n"
                            "struct Record { struct Leaf leaf; };\n"
                            "EXPORT struct Record *record_open(void) { "
                            "struct Record *p = malloc(sizeof(*p)); if (!p) abort(); "
                            "p->leaf.ch = 65; p->leaf.text = (const char *)(uintptr_t)1; ++live; return p; }\n"
                            "EXPORT void record_close(struct Record *p) { native_release(p); }\n"
                            "EXPORT struct Record *record_bad(struct Record *p, int64_t kind) { "
                            "struct Record *result = record_open(); ++bad_calls; "
                            "p->leaf.ch = kind ? UINT32_C(0x110000) : UINT32_C(0xd800); return result; }\n"
                            "EXPORT int meo_p7_exports_not_a_wrapper(void) { return 7; }\n",
                            encoding="utf-8")
        obj, archive = native / "provider.o", native / "provider.a"
        dll = native / ("provider.dll" if windows else "libprovider.so")
        pic = [] if windows else ["-fPIC"]
        if windows:
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            run([backend, "-std=c99", *pic, "-c", "-o", obj, provider])
            run(["ar", "rcs", archive, obj])
        run([backend, "-std=c99", "-shared", *pic, "-o", dll, provider])
        source.write_text('module exports; exception Failure { int64 codeValue; } '
                          'extern "C" int64 native(int64 xValue); '
                          'extern "C" NativePtr native_open(); '
                          'extern "C" void native_release(NativePtr pointerValue); '
                          'extern "C" int64 native_live(); '
                          'extern "C" int64 native_releases(); '
                          'extern "C" int64 native_bad_calls(); '
                          'extern "C" char4 native_bad_char4(int64 kindValue, c_inout c_int[] aValue); '
                          'extern "C" struct Leaf { char4 chValue as "ch"; cstring textValue2 as "text"; } '
                          'extern "C" struct Record { Leaf leaf as "leaf"; } '
                          'extern "C" c_owned Record record_open(); '
                          'extern "C" c_owned Record record_bad(c_inout Record p, int64 kindValue); '
                          'extern "C" void record_close(c_inout Record p); '
                          'export "C" int64 value() { unsafe { '
                          'own NativeResource resource = new NativeResource(native_open(), native_release); '
                          'return native(41); } } '
                          'export "C" int64 fail() { unsafe { '
                          'own NativeResource resource = new NativeResource(native_open(), native_release); '
                          'throw Failure(7); } } '
                          'export "C" int64 live() { unsafe { return native_live(); } } '
                          'export "C" int64 releases() { unsafe { return native_releases(); } } '
                          'export "C" int64 bad_calls() { unsafe { return native_bad_calls(); } } '
                          'export "C" char4 bad_char4(int64 kindValue) { unsafe { '
                          'own NativeResource resource = new NativeResource(native_open(), native_release); '
                          'own List<int64> dataOwner = new List<int64>(); dataOwner.add(3); '
                          'return native_bad_char4(kindValue, dataOwner); } } '
                          'export "C" int64 bad_record(int64 kindValue) { unsafe { '
                          'own NativeResource pOwner = new NativeResource(record_open(), record_close); '
                          'own NativeResource newOwner = new NativeResource(record_bad(pOwner, kindValue), record_close); '
                          'return 99; } }',
                          encoding="utf-8")
        consumer = root / "native-consumer.c"
        consumer.write_text('#include "exports.h"\n'
                            'int main(void) { meo_context *c = 0; int64_t value = 0; '
                            'if (meo_p7_exports_context_create(&c)) return 1; '
                            'for (int i = 0; i < 100; ++i) { '
                            'if (meo_p7_exports_value(c, &value) || value != 42 || '
                            'meo_p7_exports_live(c, &value) || value != 0 || '
                            'meo_p7_exports_fail(c, &value) != MEO_EXCEPTION || '
                            'meo_p7_exports_live(c, &value) || value != 0) return 2; } '
                            'for (int i = 0; i < 2; ++i) { '
                            'meo_context *bad = 0; int64_t before = 0, after = 0; '
                            'uint32_t result = UINT32_C(0x12345678); '
                            'if (meo_p7_exports_releases(c, &before) || '
                            'meo_p7_exports_context_create(&bad) || '
                            'meo_p7_exports_bad_char4(bad, i, &result) != MEO_FATAL || '
                            'result != UINT32_C(0x12345678)) return 3; '
                            'if (meo_p7_exports_live(c, &value) || value != 0 || '
                            'meo_p7_exports_releases(c, &after) || after != before + 1 || '
                            'meo_p7_exports_bad_calls(c, &value) || value != i + 1) return 4; '
                            'value = 123; '
                            'if (meo_p7_exports_value(bad, &value) != MEO_FAILED || value != 123 || '
                            'meo_p7_exports_context_destroy(bad) != MEO_OK || '
                            'meo_p7_exports_live(c, &value) || value != 0 || '
                            'meo_p7_exports_bad_calls(c, &value) || value != i + 1 || '
                            'meo_p7_exports_releases(c, &after) || after != before + 1) return 5; } '
                            'for (int i = 0; i < 2; ++i) { '
                            'meo_context *bad = 0; int64_t before = 0, after = 0, result = 123; '
                            'if (meo_p7_exports_releases(c, &before) || '
                            'meo_p7_exports_context_create(&bad) || '
                            'meo_p7_exports_bad_record(bad, i, &result) != MEO_FATAL || result != 123 || '
                            'meo_p7_exports_live(c, &value) || value != 0 || '
                            'meo_p7_exports_releases(c, &after) || after != before + 2 || '
                            'meo_p7_exports_bad_calls(c, &value) || value != i + 3) return 6; '
                            'if (meo_p7_exports_bad_record(bad, i, &result) != MEO_FAILED || result != 123 || '
                            'meo_p7_exports_context_destroy(bad) != MEO_OK || '
                            'meo_p7_exports_releases(c, &after) || after != before + 2) return 7; } '
                            'return meo_p7_exports_context_destroy(c) != MEO_OK; }\n',
                            encoding="utf-8")
        manifest = first / "meo.toml"
        native_manifest = manifest.read_text(encoding="utf-8")
        for provider_path in (archive, dll):
            manifest.write_text(native_manifest + f"libraries = ['native/{provider_path.name}']\n",
                                encoding="utf-8")
            native_bundle = build(first)
            native_library = native_bundle / ("exports.dll" if windows else "libexports.so")
            exports = pe_exports(native_library) if windows else elf_exports(native_library)
            if exports != {"meo_p7_exports_" + name for name in
                ("abi_version", "context_create", "context_destroy", "last_error",
                 "last_error_message", "buffer_release", "value", "fail", "live", "releases",
                 "bad_calls", "bad_char4", "bad_record")}:
                raise RuntimeError(f"Native provider leaked exports from a standalone library: {exports}")
            if windows:
                consumer_dir = root / ("native-consumer-" + provider_path.suffix[1:])
                consumer_dir.mkdir()
                native_linked = consumer_dir / "consumer.exe"
                shutil.copyfile(native_library, consumer_dir / "exports.dll")
                if provider_path == dll:
                    shutil.copyfile(dll, consumer_dir / dll.name)
            else:
                native_linked = linked
                env["LD_LIBRARY_PATH"] = os.pathsep.join((str(native_bundle), str(native), env["LD_LIBRARY_PATH"]))
            run([backend, "-std=c99", "-I", native_bundle, "-o", native_linked, consumer, native_library])
            run([native_linked])
            if not windows and provider_path == archive and "ASAN_OPTIONS" not in env:
                previous_preload = env.get("LD_PRELOAD")
                env["LD_PRELOAD"] = str(dll)
                try:
                    run([native_linked])
                finally:
                    if previous_preload is None:
                        del env["LD_PRELOAD"]
                    else:
                        env["LD_PRELOAD"] = previous_preload
        retained = native_library.read_bytes(), (native_bundle / "exports.h").read_bytes()
        if not windows:
            warning_backend = root / "warning-backend"
            warning_backend.write_text(
                "#!/usr/bin/env python3\nimport subprocess, sys\n"
                "args = [x for x in sys.argv[1:] if x != '-Wl,-z,defs']\n"
                f"result = subprocess.run([{str(clang)!r}, *args], close_fds=False)\n"
                "if '-nostdlib' in args and result.returncode == 0:\n"
                "    print(\"clang: warning: undefined dynamic symbol 'test_missing'\", file=sys.stderr)\n"
                "sys.exit(result.returncode)\n", encoding="utf-8")
            warning_backend.chmod(0o755)
            manifest.write_text(native_manifest + "libraries = ['native/provider.a']\n", encoding="utf-8")
            saved_backend = env["MEO_CLANG"]
            env["MEO_CLANG"] = str(warning_backend)
            try:
                result = run([compiler, "build"], cwd=first, expect=1)
            finally:
                env["MEO_CLANG"] = saved_backend
            if ("undefined dynamic symbol" not in result.stderr or
                "could not verify native shared-library dependencies" not in result.stderr):
                raise RuntimeError(f"Unresolved linker warning was not rejected: {result.stderr}")
            if (native_library.read_bytes(), (native_bundle / "exports.h").read_bytes()) != retained:
                raise RuntimeError("Unresolved linker warning changed an earlier bundle")
        collision = native / ("exports.dll" if windows else "collision.so")
        if windows:
            shutil.copyfile(dll, collision)
        else:
            run([backend, "-std=c99", "-shared", *pic, "-Wl,-soname=libexports.so",
                 "-o", collision, provider])
        manifest.write_text(native_manifest + f"libraries = ['native/{collision.name}']\n", encoding="utf-8")
        result = run([compiler, "build"], cwd=first, expect=1)
        if "conflicts with the output library" not in result.stderr:
            raise RuntimeError(f"Native provider/output name collision was not rejected: {result.stderr}")
        if (native_library.read_bytes(), (native_bundle / "exports.h").read_bytes()) != retained:
            raise RuntimeError("Provider name collision changed an earlier bundle")
        broken_source, broken_object, broken_archive = (native / "broken.c", native / "broken.o",
                                                        native / "broken.a")
        broken_source.write_text(
            "#include <stdint.h>\nint64_t native_missing(void);\n" +
            provider.read_text(encoding="utf-8").replace("return x + 1;", "return x + native_missing();"),
            encoding="utf-8")
        if windows:
            build_windows_coff_archive(compiler, broken_source, broken_archive, root)
        else:
            run([backend, "-std=c99", *pic, "-c", "-o", broken_object, broken_source])
            run(["ar", "rcs", broken_archive, broken_object])
        manifest.write_text(native_manifest + "libraries = ['native/broken.a']\n", encoding="utf-8")
        result = run([compiler, "build"], cwd=first, expect=1)
        if "native_missing" not in result.stderr:
            raise RuntimeError(f"Unresolved provider dependency was not reported: {result.stderr}")
        if (native_library.read_bytes(), (native_bundle / "exports.h").read_bytes()) != retained:
            raise RuntimeError("Unresolved provider dependency changed an earlier bundle")
        for libraries, diagnostic in (
            ("", "explicitly supplied native librar"),
            ("libraries = ['native/provider.a', 'native/" + dll.name + "']\n",
             "multiple explicitly supplied native libraries provide"),
        ):
            manifest.write_text(native_manifest + libraries, encoding="utf-8")
            result = run([compiler, "build"], cwd=first, expect=1)
            if diagnostic not in result.stderr:
                raise RuntimeError(f"Incorrect native provider rejection: {result.stderr}")
            if (native_library.read_bytes(), (native_bundle / "exports.h").read_bytes()) != retained:
                raise RuntimeError("Rejected native provider build changed an earlier bundle")
            if list(temporary.iterdir()) or list((first / "build").glob(".meo-library-*")):
                raise RuntimeError("Rejected native provider build left staging files")
        manifest.write_text(native_manifest + "libraries = ['native/provider.a']\n", encoding="utf-8")
        (native / "api.h").write_text("#include <stdint.h>\nint64_t native(int64_t, int64_t);\n",
                                    encoding="utf-8")
        result = run([compiler, "build"], cwd=first, expect=1)
        if "header" not in result.stderr.lower():
            raise RuntimeError(f"Incorrect native header rejection: {result.stderr}")
        if (native_library.read_bytes(), (native_bundle / "exports.h").read_bytes()) != retained:
            raise RuntimeError("Rejected native header changed an earlier bundle")
        if list(temporary.iterdir()) or list((first / "build").glob(".meo-library-*")):
            raise RuntimeError("Rejected native header left staging files")
        manifest.write_text(native_manifest, encoding="utf-8")
        dep_native = dependency / "native"
        dep_native.mkdir()
        shutil.copyfile(archive, dep_native / "provider.a")
        (dep_native / "api.h").write_text(
            "#include <stdint.h>\nint64_t native(int64_t);\n", encoding="utf-8")
        with (dependency / "meo.toml").open("a", encoding="utf-8") as dep_manifest:
            dep_manifest.write("[native]\nheaders = ['native/api.h']\nlibraries = ['native/provider.a']\n")
        (dependency / "src" / "dep" / "lib.meo").write_text(
            'module dep; extern "C" int64 native(int64 xValue); '
            'public int64 internal() { unsafe { return native(41); } }', encoding="utf-8")
        dependency_bundle = build(scoped)
        dependency_library = dependency_bundle / ("scoped.dll" if windows else "libscoped.so")
        consumer.write_text('#include "scoped.h"\n'
                            'int main(void) { meo_context *c = 0; int64_t value = 0; '
                            'if (meo_p6_scoped_context_create(&c) || '
                            'meo_p6_scoped_value(c, &value) || value != 42 || '
                            'meo_p6_scoped_context_destroy(c)) return 1; return 0; }\n',
                            encoding="utf-8")
        if windows:
            shutil.copyfile(dependency_library, root / "scoped.dll")
        else:
            env["LD_LIBRARY_PATH"] = str(dependency_bundle) + os.pathsep + env["LD_LIBRARY_PATH"]
        run([backend, "-std=c99", "-I", dependency_bundle, "-o", linked, consumer, dependency_library])
        run([linked])
        example = root / "example"
        shutil.copytree(ROOT / "examples" / "93_c_library", example)
        example_bundle = build(example)
        example_library = example_bundle / ("calculator.dll" if windows else "libcalculator.so")
        if windows:
            shutil.copyfile(example_library, root / example_library.name)
        else:
            env["LD_LIBRARY_PATH"] = str(example_bundle) + os.pathsep + env["LD_LIBRARY_PATH"]
        run([backend, "-std=c99", "-I", example_bundle, "-o", linked, example / "consumer.c", example_library])
        if run([linked]).stdout.strip() != "42":
            raise RuntimeError("C library example returned an incorrect result")
        print("PASS standalone library bundles, consumers, symbol isolation and failure preservation", flush=True)
    subprocess.run([sys.executable, "-B", str(FIXTURES / "stdlib/packages/library_stage_tests.py"),
                    "--compiler", str(compiler), "--cc", str(backend)],
                   check=True, timeout=300)


if __name__ == "__main__":
    main()
