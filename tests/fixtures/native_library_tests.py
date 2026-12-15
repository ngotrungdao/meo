#!/usr/bin/env python3
"""Verify native archive and DLL provider validation and linking."""

import argparse
import os
from pathlib import Path
import shutil
import struct
import tempfile

from package_build_tests import exclusive_file
from test_support import run_command, windows_clang_environment


FIXTURES = Path(__file__).resolve().parent


def test_coff_archives(tcc, root, driver, clang, sysroot):
    probe = root / "coff-archive-probe.exe"
    status, text = run_command(
        [tcc, "-std=c99", "-I", driver, "-o", probe,
         FIXTURES / "windows_coff_archive_probe.c", driver / "native" / "pe-x64" / "native_pe.c",
         driver / "native" / "archive" / "native_archive.c", driver / "common" / "native_symbols.c"], root)
    if status:
        raise RuntimeError(f"Could not build COFF archive probe: {text}")

    def object_file(*, machine=0x8664, code=True, function=True):
        data = bytearray(83)
        struct.pack_into("<HHIIIHH", data, 0, machine, 1, 0, 61, 1, 0, 0)
        data[20:25] = b".text"
        struct.pack_into("<II", data, 36, 1, 60)
        struct.pack_into("<I", data, 56, 0x60000020 if code else 0xC0000040)
        data[60] = 0xC3
        data[61:64] = b"foo"
        struct.pack_into("<IhHBB", data, 69, 0, 1, 0x20 if function else 0, 2, 0)
        struct.pack_into("<I", data, 79, 4)
        return bytes(data)

    def section_object(name, long_name=False):
        data = bytearray(object_file())
        data[60:60] = bytes(40)
        struct.pack_into("<H", data, 2, 2)
        struct.pack_into("<I", data, 8, 101)
        struct.pack_into("<I", data, 40, 100)
        data[60:68] = b"/4\0\0\0\0\0\0" if long_name else name.ljust(8, b"\0")
        if long_name:
            struct.pack_into("<I", data, 119, 4 + len(name) + 1)
            data.extend(name + b"\0")
        content = b" /DEFAULTLIB:unexpected.lib"
        struct.pack_into("<II", data, 76, len(content), len(data))
        struct.pack_into("<I", data, 96, 0x00100A00)
        data.extend(content)
        return bytes(data)

    def uninitialized_object():
        data = bytearray(section_object(b".bss"))
        struct.pack_into("<II", data, 76, 8, 0)
        struct.pack_into("<I", data, 96, 0xC0000080)
        return bytes(data)

    def uninitialized_function():
        data = bytearray(object_file())
        struct.pack_into("<I", data, 40, 0)
        struct.pack_into("<I", data, 56, 0x600000A0)
        return bytes(data)

    def weak_alias(target=2):
        data = bytearray(object_file())
        data[79:79] = bytes(36)
        struct.pack_into("<I", data, 12, 3)
        struct.pack_into("<IhHBB", data, 69, 0, 0, 0, 105, 1)
        struct.pack_into("<II", data, 79, target, 3)
        data[97:102] = b".weak"
        struct.pack_into("<IhHBB", data, 105, 0, 1, 0x20, 2, 0)
        return bytes(data)

    def member(name, content):
        header = (f"{name:<16}{'0':<12}{'0':<6}{'0':<6}{'0':<8}{len(content):<10}`\n").encode("ascii")
        return header + content + (b"\n" if len(content) & 1 else b"")

    def archive(obj, *, index_name=b"foo", index_offset=80):
        table = struct.pack(">II", 1, index_offset) + index_name + b"\0"
        return b"!<arch>\n" + member("/", table) + member("obj.o/", obj)

    def coff_archive(*, obj=None, second_name=b"foo", second_member=1, long_name=False):
        names = member("//", b"long-coff-object.obj\0") if long_name else b""
        first_size = len(member("/", struct.pack(">II", 1, 0) + b"foo\0"))
        second_size = len(member("/", struct.pack("<IIIH", 1, 0, 1, 1) + second_name + b"\0"))
        offset = 8 + first_size + second_size + len(names)
        first = struct.pack(">II", 1, offset) + b"foo\0"
        second = struct.pack("<IIIH", 1, offset, 1, second_member) + second_name + b"\0"
        return (b"!<arch>\n" + member("/", first) + member("/", second) + names +
                member("/0" if long_name else "obj.o/", object_file() if obj is None else obj))

    def coff_two_members(second_member):
        first_obj = member("one.o/", object_file())
        second_data = bytearray(object_file())
        second_data[61:64] = b"bar"
        second_obj = member("two.o/", second_data)
        first_size = len(member("/", struct.pack(">II", 1, 0) + b"foo\0"))
        second_size = len(member("/", struct.pack("<IIIIH", 2, 0, 0, 1, second_member) + b"foo\0"))
        first_offset = 8 + first_size + second_size
        second_offset = first_offset + len(first_obj)
        first = struct.pack(">II", 1, first_offset) + b"foo\0"
        second = struct.pack("<IIIIH", 2, first_offset, second_offset, 1, second_member) + b"foo\0"
        return b"!<arch>\n" + member("/", first) + member("/", second) + first_obj + second_obj

    cases = (
        ("valid", archive(object_file()), True),
        ("wrong-architecture", archive(object_file(machine=0xAA64)), False),
        ("data-symbol", archive(object_file(code=False, function=False)), False),
        ("wrong-index", archive(object_file(), index_name=b"bar"), False),
        ("invalid-index-offset", archive(object_file(), index_offset=81), False),
        ("ordinary-section", archive(section_object(b".allowed")), True),
        ("long-ordinary-section", archive(section_object(b".allowed", long_name=True)), True),
        ("uninitialized-data", archive(uninitialized_object()), True),
        ("uninitialized-function", archive(uninitialized_function()), False),
        ("weak-function-provider", archive(weak_alias()), True),
        ("weak-alias-to-auxiliary", archive(weak_alias(target=1)), False),
        ("weak-alias-out-of-range", archive(weak_alias(target=3)), False),
        ("weak-alias-not-indexed", archive(weak_alias(), index_name=b"bar"), False),
        ("linker-directives", archive(section_object(b".drectve")), False),
        ("long-linker-directives", archive(section_object(b".drectve", long_name=True)), False),
        ("coff-two-indexes", coff_archive(), True),
        ("coff-long-name", coff_archive(long_name=True), True),
        ("coff-two-members", coff_two_members(1), True),
        ("coff-wrong-provider-index", coff_two_members(2), False),
        ("coff-mismatched-indexes", coff_archive(second_name=b"bar"), False),
        ("coff-invalid-member-index", coff_archive(second_member=0), False),
        ("coff-truncated-index", coff_archive()[:100], False),
        ("truncated", archive(object_file())[:-2], False),
    )
    for name, data, expected in cases:
        path = root / f"coff-{name}.a"
        path.write_bytes(data)
        status, text = run_command([probe, path, "foo"], root)
        if (status == 0) != expected:
            raise RuntimeError(f"COFF archive test {name!r} produced unexpected status {status}: {text}")

    allocation_probe = root / "coff-allocation-probe.exe"
    status, text = run_command(
        [tcc, "-std=c99", "-I", driver, "-o", allocation_probe,
         FIXTURES / "linux_native_archive_probe.c"], root)
    if status:
        raise RuntimeError(f"Could not build COFF allocation probe: {text}")
    path = root / "coff-allocation.a"
    path.write_bytes(coff_archive(long_name=True))
    status, text = run_command([allocation_probe, path, "foo", "coff", "0"], root)
    if status:
        raise RuntimeError(f"COFF allocation probe failed: {text}")
    result = tuple(map(int, text.split()))
    if result[:2] != (1, 1) or result[2] == 0:
        raise RuntimeError(f"COFF allocation probe did not inspect the provider: {text}")
    for failure in range(1, result[2] + 1):
        status, text = run_command([allocation_probe, path, "foo", "coff", str(failure)], root)
        if status or int(text.split()[0]) != 0:
            raise RuntimeError(f"COFF allocation failure {failure} was not cleaned up: {text}")

    if clang:
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu", f"--sysroot={sysroot}"]
        clang_env = windows_clang_environment(clang)
        source, obj = root / "coff-provider.c", root / "coff-provider.o"
        for name, definition, expected in (
            ("uninitialized-data", "int value; int foo(void) { return ++value; }", True),
            ("directives", "__declspec(dllexport) int foo(void) { return 1; }", False),
        ):
            source.write_text(definition, encoding="utf-8")
            status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
            if status:
                raise RuntimeError(f"Could not compile COFF {name} fixture: {text}")
            path = root / f"real-coff-{name}.lib"
            path.write_bytes(coff_archive(obj=obj.read_bytes(), long_name=True))
            status, text = run_command([probe, path, "foo"], root)
            if (status == 0) != expected:
                raise RuntimeError(f"Real COFF {name} inspection failed: {text}")
            if expected:
                main, executable = root / "coff-main.c", root / "coff-main.exe"
                main.write_text("extern int foo(void); int main(void) { return foo() != 1; }", encoding="utf-8")
                status, text = run_command(
                    [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
                     "-static", main, path, "-o", executable], root, clang_env)
                if status:
                    raise RuntimeError(f"Could not link real COFF archive: {text}")
                status, text = run_command([executable], root)
                if status:
                    raise RuntimeError(f"Real COFF archive executable failed: {text}")

        source.write_text("__attribute__((weak)) int foo(void) { return 99; } "
                          "int force(void) { return 7; }", encoding="utf-8")
        status, text = run_command([clang, *flags, "-c", source, "-o", obj], root, clang_env)
        if status:
            raise RuntimeError(f"Could not compile COFF weak alias fixture: {text}")
        path = root / "real-coff-weak-alias.a"
        path.write_bytes(archive(obj.read_bytes()))
        status, text = run_command([probe, path, "foo"], root)
        if status:
            raise RuntimeError(f"Clang COFF weak provider was not recognized: {text}")
        status, text = run_command([probe, path, "foo", "no-provider"], root)
        if status == 0:
            raise RuntimeError(f"Clang COFF weak alias was ignored as a provider: {text}")
        provider_probe = root / "coff-provider-probe.exe"
        status, text = run_command(
            [tcc, "-std=c99", "-I", driver, "-o", provider_probe,
             FIXTURES / "windows_coff_provider_probe.c", driver / "host" / "windows" / "native_libraries.c",
             driver / "native" / "pe-x64" / "native_pe.c", driver / "native" / "archive" / "native_archive.c",
             driver / "common" / "native_symbols.c"], root)
        if status:
            raise RuntimeError(f"Could not build COFF provider accounting probe: {text}")
        symbols = root / "coff-symbols.txt"
        symbols.write_bytes(b"foo 0 1\n")
        provider_env = dict(os.environ)
        provider_env.update(VO4_TEST_COFF_FIRST=str(path), VO4_TEST_COFF_SYMBOLS=str(symbols))
        provider_env.pop("VO4_TEST_COFF_SECOND", None)
        status, text = run_command([provider_probe], root, provider_env)
        if status:
            raise RuntimeError(f"Single weak COFF provider was not accepted: {text}")
        provider_env["VO4_TEST_COFF_SECOND"] = str(root / "real-coff-uninitialized-data.lib")
        status, text = run_command([provider_probe], root, provider_env)
        if status == 0 or "multiple explicitly supplied native libraries provide 'foo'" not in text:
            raise RuntimeError(f"Conflicting weak COFF provider was not rejected: {text}")
        main, executable = root / "coff-weak-main.c", root / "coff-weak-main.exe"
        main.write_text("extern int foo(void); int main(void) { return foo() != 99; }", encoding="utf-8")
        status, text = run_command(
            [clang, *flags, f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc",
             "-static", main, path, "-o", executable], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link Clang COFF weak provider: {text}")
        status, text = run_command([executable], root)
        if status:
            raise RuntimeError(f"Clang COFF weak provider execution failed: {text}")


def rva_offset(data, pe, rva):
    count = struct.unpack_from("<H", data, pe + 6)[0]
    section = pe + 24 + struct.unpack_from("<H", data, pe + 20)[0]
    for index in range(count):
        base = section + 40 * index
        address, size = struct.unpack_from("<II", data, base + 12)
        if address <= rva < address + size:
            return struct.unpack_from("<I", data, base + 20)[0] + rva - address
    raise RuntimeError(f"RVA not found in fixture: {rva}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    parser.add_argument("--clang", type=Path)
    parser.add_argument("--sysroot", type=Path)
    args = parser.parse_args()
    if bool(args.clang) != bool(args.sysroot):
        parser.error("--clang and --sysroot must be supplied together")
    if args.clang and os.name != "nt":
        parser.error("--clang COFF archive tests require Windows")
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    with tempfile.TemporaryDirectory(prefix="native-library-tests-") as directory:
        root = Path(directory)
        libs = root / "libs \u5934"
        libs.mkdir()
        source, output, exe = root / "program.vo4", root / "program.c", root / "program.exe"
        header, provider, obj = root / "api.h", root / "provider.c", root / "provider.o"
        archive, dll, marker = root / "provider.a", root / "provider.dll", root / "loaded-marker"
        unicode_dll = libs / "provider.dll"
        emit = ["--emit-c", "--c-header", header, source, output]
        add_source = 'extern "C" int64 add(int64 v_a, int64 v_b); void main() { unsafe { print(add(1, 2)); } }'
        add_header = "#include <stdint.h>\nint64_t add(int64_t, int64_t);"
        driver = FIXTURES.parent.parent / "compiler" / "src" / "driver"
        for name, sources in (
            ("archive-boundary", (FIXTURES / "native_archive_boundary_probe.c",
                                  driver / "native" / "archive" / "native_archive.c")),
            ("pe-boundary", (FIXTURES / "native_pe_boundary_probe.c",
                             driver / "native" / "pe-x64" / "native_pe.c",
                             driver / "common" / "native_symbols.c")),
        ):
            probe = root / (name + ".exe")
            status, text = run_command([tcc, "-std=c99", "-I", driver, "-o", probe, *sources], root)
            if status:
                raise RuntimeError(f"Could not build {name} probe: {text}")
            status, text = run_command([probe], root)
            if status:
                raise RuntimeError(f"{name} probe failed: {text}")
        if os.name == "nt":
            test_coff_archives(tcc, root, driver, args.clang.resolve() if args.clang else None,
                               args.sysroot.resolve() if args.sysroot else None)

        def write(path, text):
            path.write_text(text, encoding="utf-8")

        def run(executable, arguments=(), env=None):
            return run_command([executable, *arguments], root, env)

        def require(executable, arguments=(), expected=None, env=None):
            status, text = run(executable, arguments, env)
            if status or (expected is not None and text != expected):
                raise RuntimeError(f"{executable} failed ({status}): {text}")
            return text

        def tcc_run(*arguments):
            require(tcc, arguments)

        def reject(arguments, expected):
            write(output, "preserved")
            status, text = run(compiler, arguments)
            if status == 0 or expected not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected native provider failure {expected!r}: {text}")

        def reject_executable(arguments, expected=None):
            status, text = run(compiler, arguments)
            if (status == 0 or (expected is not None and expected not in text)
                    or exe.read_text(encoding="utf-8") != "previous executable"):
                raise RuntimeError(f"Executable failure did not preserve the previous output: {text}")

        write(source, add_source)
        write(header, add_header)
        escaped_marker = str(marker).replace("\\", "\\\\")
        write(provider, "#include <stdint.h>\n#include <windows.h>\n"
              "__declspec(dllexport) int64_t add(int64_t a, int64_t b) { return a + b; }\n"
              "BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) { if (reason == DLL_PROCESS_ATTACH) { "
              f'HANDLE f = CreateFileA("{escaped_marker}", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); '
              "if (f != INVALID_HANDLE_VALUE) CloseHandle(f); } return 1; }")
        tcc_run("-std=c99", "-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", archive, obj)
        tcc_run("-shared", "-o", dll, provider)
        loader_source, loader = root / "loader.c", root / "loader.exe"
        escaped_dll = str(dll).replace("\\", "\\\\")
        write(loader_source, f'#include <windows.h>\nint main(void) {{ HMODULE h = LoadLibraryA("{escaped_dll}"); '
              "if (!h) return 1; FreeLibrary(h); return 0; }")
        tcc_run("-o", loader, loader_source)
        require(loader)
        if not marker.exists():
            raise RuntimeError("DLL load detector did not fire")
        marker.unlink()
        shutil.copyfile(dll, unicode_dll)
        require(compiler, [*emit, "--native-lib", unicode_dll])
        if marker.exists():
            raise RuntimeError("DLL provider inspection loaded the DLL")
        dll.unlink()
        require(compiler, ["--c-header", header, "--native-lib", unicode_dll, source])
        if marker.exists() or dll.exists():
            raise RuntimeError("DLL executable build loaded or copied the DLL")
        shutil.copyfile(unicode_dll, dll)
        require(exe, expected="3")
        if not marker.exists():
            raise RuntimeError("DLL executable did not load the provider")
        marker.unlink()
        require(compiler, [*emit, "--native-lib", archive, "--native-lib", archive])
        hard_link = root / "alias.a"
        os.link(archive, hard_link)
        require(compiler, [*emit, "--native-lib", archive, "--native-lib", hard_link])
        require(compiler, ["--c-header", header, "--native-lib", archive, "--native-lib", hard_link, source])
        require(exe, expected="3")
        reject([*emit, "--native-lib", archive, "--native-lib", dll], "multiple explicitly supplied native libraries provide")
        reject(["--c-header", header, source], "no explicitly supplied native library provides 'add'")
        reject([*emit, "--native-lib", root / "missing.a"], "could not open native library")
        reject([*emit, "--native-lib", provider], "malformed, unsupported, or incompatible")
        renamed, deployed = libs / "renamed.dll", root / "renamed.dll"
        shutil.copyfile(dll, renamed)
        require(compiler, ["--c-header", header, "--native-lib", renamed, source])
        if deployed.exists() or marker.exists():
            raise RuntimeError("Renamed DLL build loaded or copied the DLL")
        shutil.copyfile(renamed, deployed)
        require(exe, expected="3")
        if not marker.exists():
            raise RuntimeError("Renamed DLL import did not load the provider")
        marker.unlink()
        extensionless = libs / "native"
        shutil.copyfile(dll, extensionless)
        write(exe, "previous executable")
        reject_executable(["--c-header", header, "--native-lib", extensionless, source], "must have a filename extension")
        reject_executable(["--c-header", header, "--native-lib", unicode_dll, "--native-lib", dll, source], "same DLL name")

        probe_dir = root / "link-probe"
        probe_lib = probe_dir / "tcc" / "lib"
        probe_lib.mkdir(parents=True)
        probe_compiler, probe_tcc = probe_dir / "vo4c.exe", probe_dir / "tcc" / "tcc.exe"
        probe_dll, probe_marker = probe_dir / "snapshot.dll", probe_dir / "marker"
        shutil.copyfile(compiler, probe_compiler)
        for name in ("crt1.o", "libtcc1.a", "msvcrt.def", "kernel32.def"):
            shutil.copyfile(tcc.parent / "lib" / name, probe_lib / name)
        tcc_run("-o", probe_tcc, FIXTURES / "native_link_backend_probe.c", "-lshell32")
        shutil.copyfile(dll, probe_dll)
        env = os.environ.copy()
        env.update(VO4_NATIVE_TEST_BACKEND=str(tcc), VO4_NATIVE_TEST_LIBRARY=str(probe_dll),
                   VO4_NATIVE_TEST_MARKER=str(probe_marker))
        scratch = root / "runtime-failure-temp"
        scratch.mkdir()
        failure_env = dict(env, TMP=str(scratch), TEMP=str(scratch))
        for name in ("crt1.o", "msvcrt.def", "kernel32.def", "libtcc1.a"):
            runtime = probe_lib / name
            held = probe_lib / (name + ".held")
            runtime.rename(held)
            try:
                write(exe, "previous executable")
                status, text = run(probe_compiler, ["--c-header", header, "--native-lib", archive, source],
                                   env=failure_env)
                if (status == 0 or "could not prepare bundled TCC runtime" not in text or
                        exe.read_text(encoding="utf-8") != "previous executable"):
                    raise RuntimeError(f"Missing runtime {name} did not preserve the executable: {text}")
                if list(scratch.iterdir()):
                    raise RuntimeError(f"Missing runtime {name} left temporary files: {list(scratch.iterdir())}")
            finally:
                held.rename(runtime)
        require(probe_compiler, ["--c-header", header, "--native-lib", probe_dll, source], env=env)
        if not probe_marker.exists() or probe_marker.read_text(encoding="utf-8") != "locked" or probe_dll.read_text(encoding="utf-8") != "changed":
            raise RuntimeError("Native snapshot was not protected during linking")
        shutil.copyfile(dll, root / "snapshot.dll")
        require(exe, expected="3")
        marker.unlink()
        unicode_source = libs / "unicode app.vo4"
        shutil.copyfile(source, unicode_source)
        require(compiler, ["--c-header", header, "--native-lib", archive, unicode_source])
        require(libs / "unicode app.exe", expected="3")

        first, second = root / "first.a", root / "second.a"
        write(provider, "#include <stdint.h>\nextern int64_t helper(void); int64_t add(int64_t a, int64_t b) { return a + b + helper(); }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", first, obj)
        write(provider, "#include <stdint.h>\nint64_t helper(void) { return 4; }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", second, obj)
        require(compiler, ["--c-header", header, "--native-lib", first, "--native-lib", second, source])
        require(exe, expected="7")
        write(exe, "previous executable")
        reject_executable(["--c-header", header, "--native-lib", first, source])
        with exclusive_file(exe):
            status, text = run(compiler, ["--c-header", header, "--native-lib", archive, source])
            if status == 0 or "could not save executable" not in text:
                raise RuntimeError(f"Locked executable was unexpectedly replaced: {text}")
        if exe.read_text(encoding="utf-8") != "previous executable":
            raise RuntimeError("Failed executable replacement changed the existing executable")
        weak = root / "weak.a"
        write(provider, "#include <stdint.h>\n__attribute__((weak)) int64_t add(int64_t a, int64_t b) { return a + b; }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", weak, obj)
        require(compiler, [*emit, "--native-lib", weak])

        modules = [root / name for name in ("app", "a", "b")]
        for folder in modules:
            folder.mkdir()
        module_files = [folder / "main.vo4" for folder in modules]
        write(module_files[0], "module app; import a; import b; void main() { print(a.value() + b.value()); }")
        write(module_files[1], 'module a; extern "C" int64 add(int64 v_x, int64 v_y); public int64 value() { unsafe { return add(1, 2); } }')
        write(module_files[2], 'module b; extern "C" int64 add(int64 v_a, int64 v_b); public int64 value() { unsafe { return add(3, 4); } }')
        require(compiler, ["--emit-c", "--c-header", header, "--native-lib", archive, module_files[0], output])
        require(compiler, ["--c-header", header, "--native-lib", archive, module_files[0]])
        require(modules[0] / "main.exe", expected="10")
        shutil.copyfile(dll, modules[0] / "provider.dll")
        require(compiler, ["--c-header", header, "--native-lib", dll, module_files[0]])
        if marker.exists():
            raise RuntimeError("Module DLL executable loaded provider during link")
        require(modules[0] / "main.exe", expected="10")
        if not marker.exists():
            raise RuntimeError("Module DLL executable did not load provider")
        marker.unlink()

        write(header, "double cos(double);")
        write(source, 'extern "C" float64 cos(float64 v_x); void main() { unsafe { print(cos(0.0)); } }')
        reject([*emit, "--native-lib", archive], "no explicitly supplied native library provides 'cos'")
        collision_dll, collision_archive = root / "collision.dll", root / "collision.a"
        write(provider, "__declspec(dllexport) double cos(double x) { return 123.0; }")
        tcc_run("-shared", "-o", collision_dll, provider)
        write(provider, "__attribute__((weak)) double cos(double x) { return 123.0; }")
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", collision_archive, obj)
        for library in (collision_dll, collision_archive):
            require(compiler, [*emit, "--native-lib", library])
            write(exe, "previous executable")
            require(compiler, ["--c-header", header, "--native-lib", library, source])
            require(exe, expected="123")
        write(header, "#include <stdint.h>\nint64_t _start(void);")
        write(source, 'extern "C" int64 _start(); void main() { unsafe { print(_start()); } }')
        write(provider, "#include <stdint.h>\n__attribute__((weak)) int64_t _start(void) { return 123; }")
        runtime = root / "runtime-collision.a"
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", runtime, obj)
        write(exe, "previous executable")
        reject_executable(["--c-header", header, "--native-lib", runtime, source], "conflicts with the bundled TCC runtime")
        write(header, add_header)
        write(source, "void main() {}")
        require(compiler, ["--c-header", header, "--native-lib", archive, source])
        write(source, add_source)
        data_dll, data_archive = root / "data.dll", root / "data.a"
        write(provider, "#include <stdint.h>\n__declspec(dllexport) int64_t add = 1;")
        tcc_run("-shared", "-o", data_dll, provider)
        tcc_run("-c", "-o", obj, provider)
        tcc_run("-ar", "rcs", data_archive, obj)
        for library in (data_dll, data_archive):
            reject([*emit, "--native-lib", library], "native symbol 'add' is not a function")
        write(provider, "#include <stdint.h>\nstatic int64_t add(int64_t a, int64_t b) { return a + b; } int another(void) { return 1; }")
        tcc_run("-c", "-o", obj, provider)
        missing = root / "missing.a"
        tcc_run("-ar", "rcs", missing, obj)
        reject([*emit, "--native-lib", missing], "no explicitly supplied native library provides 'add'")

        dll_bytes = bytearray(dll.read_bytes())
        pe = struct.unpack_from("<I", dll_bytes, 60)[0]
        dll_bytes[pe + 4:pe + 6] = b"\x4c\x01"
        wrong_arch = root / "wrong-arch.dll"
        wrong_arch.write_bytes(dll_bytes)
        reject([*emit, "--native-lib", wrong_arch], "malformed, unsupported, or incompatible")
        dll_bytes = bytearray(dll.read_bytes())
        export_rva = struct.unpack_from("<I", dll_bytes, pe + 24 + 112)[0]
        export = rva_offset(dll_bytes, pe, export_rva)
        function_rva = struct.unpack_from("<I", dll_bytes, export + 28)[0]
        function = rva_offset(dll_bytes, pe, function_rva)
        struct.pack_into("<I", dll_bytes, function, export_rva)
        forward = root / "forward.dll"
        forward.write_bytes(dll_bytes)
        reject([*emit, "--native-lib", forward], "forwarded DLL export")

        archive_bytes = bytearray(archive.read_bytes())
        index_size = int(archive_bytes[56:66].decode("ascii").strip())
        next_member = 68 + index_size + index_size % 2
        long_name = b"a_long_native_object_filename.o/\n"
        long_header = (f'{"//":<16}{0:<12}{0:<6}{0:<6}{"100644":<8}{len(long_name):<10}`\n').encode("ascii")
        extra = long_header + long_name + (b"\n" if len(long_name) % 2 else b"")
        long_bytes = archive_bytes[:next_member] + extra + archive_bytes[next_member:]
        index_entries = struct.unpack_from(">I", long_bytes, 68)[0]
        for index in range(index_entries):
            position = 72 + 4 * index
            struct.pack_into(">I", long_bytes, position, struct.unpack_from(">I", long_bytes, position)[0] + len(extra))
        long_bytes[next_member + len(extra):next_member + len(extra) + 16] = b"/0".ljust(16, b" ")
        long_archive = root / "long.a"
        long_archive.write_bytes(long_bytes)
        require(compiler, [*emit, "--native-lib", long_archive])
        tcc_run("-o", exe, output, long_archive)
        require(exe, expected="3")
        long_bytes[next_member + len(extra) + 1] = ord("9")
        bad_long = root / "bad-long.a"
        bad_long.write_bytes(long_bytes)
        reject([*emit, "--native-lib", bad_long], "malformed, unsupported, or incompatible")
        wrong_object = archive_bytes[:]
        wrong_object[next_member + 60 + 18:next_member + 60 + 20] = b"\x03\x00"
        wrong_archive = root / "wrong-arch.a"
        wrong_archive.write_bytes(wrong_object)
        reject([*emit, "--native-lib", wrong_archive], "malformed, unsupported, or incompatible")
        unindexed = root / "unindexed.a"
        unindexed.write_bytes(archive_bytes[:8] + archive_bytes[next_member:])
        reject([*emit, "--native-lib", unindexed], "malformed, unsupported, or incompatible")
        archive_bytes[72:76] = b"\x00\x00\x00\x01"
        broken = root / "broken.a"
        broken.write_bytes(archive_bytes)
        reject([*emit, "--native-lib", broken], "malformed, unsupported, or incompatible")
        if marker.exists():
            raise RuntimeError("A native DLL ran during validation")
        print("PASS native library provider validation", flush=True)


if __name__ == "__main__":
    main()
