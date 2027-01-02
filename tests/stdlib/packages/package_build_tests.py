#!/usr/bin/env python3
"""Exercise package builds, lockfiles, native dependencies, and failure handling."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.compiler import probe_command

import argparse
from contextlib import contextmanager
import ctypes
import json
import os
import shutil
import tempfile

from tests.support.test_support import build_windows_coff_archive, find_archiver, run_command


FIXTURES = TESTS


@contextmanager
def exclusive_file(path):
    if os.name != "nt":
        raise RuntimeError("The package build lock test requires Windows")
    from ctypes import wintypes

    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                                   wintypes.LPVOID, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel.CloseHandle.restype = wintypes.BOOL
    handle = kernel.CreateFileW(str(path), 0xC0000000, 0, None, 4, 0x80, None)
    if handle == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        if not kernel.CloseHandle(handle):
            raise ctypes.WinError(ctypes.get_last_error())


@contextmanager
def junction(path, target):
    if os.name != "nt":
        raise RuntimeError("The package junction tests require Windows")
    status, text = run_command([os.environ["COMSPEC"], "/c", "mklink", "/J", path, target], path.parent)
    if status:
        raise RuntimeError(f"Could not create junction {path}: {text}")
    try:
        yield
    finally:
        os.rmdir(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    cc = args.cc.resolve()
    clang = probe_command(compiler, cc)
    ar = find_archiver(cc) if os.name != "nt" else None
    data = json.loads((FIXTURES / "stdlib/packages/package_build_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="meo-packages-") as directory:
        root = Path(directory)
        temporary = root / "temp"
        temporary.mkdir()
        build_env = dict(os.environ, TEMP=str(temporary), TMP=str(temporary))
        repository = TESTS.parent
        probe = root / "package-compile-probe.exe"
        status, text = run_command(
            [*clang, "-std=c99", "-I", repository / "compiler" / "include",
             "-I", repository / "driver",
             "-I", repository / "third_party" / "tomlc17", "-o", probe,
             FIXTURES / "stdlib/packages/providers/package_compile_probe.c",
             repository / "driver/common/package_manifest.c",
             repository / "third_party/tomlc17/tomlc17.c"], root)
        if status:
            raise RuntimeError(f"Could not build package compilation cleanup probe: {text}")
        status, text = run_command([probe], root)
        if (status or "cannot finish generated C file" not in text or
                "cannot finish temporary declaration file" not in text):
            raise RuntimeError(f"Package compilation cleanup probe failed: {text}")
        path_probe = root / "package-path-probe.exe"
        status, text = run_command(
            [*clang, "-std=c99", "-I", repository / "compiler" / "include",
             "-I", repository / "driver",
             "-I", repository / "third_party" / "tomlc17", "-o", path_probe,
             FIXTURES / "stdlib/packages/providers/package_path_probe.c"], root)
        if status:
            raise RuntimeError(f"Could not build package path probe: {text}")
        status, text = run_command([path_probe], root)
        if status:
            raise RuntimeError(f"Package path probe failed: {text}")

        def write(relative, text):
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("w", encoding="utf-8", newline="\n") as stream:
                stream.write(text)

        def manifest(name, kind="library", deps=None, extra=""):
            text = f"[package]\nname = '{name}'\nkind = '{kind}'\n"
            if deps:
                text += "[dependencies]\n" + "".join(f"{key} = {{ path = '{value}' }}\n" for key, value in deps)
            return text + extra

        def command(package, *arguments):
            result = run_command([compiler, *arguments], root / package, env=build_env)
            leftovers = list(temporary.iterdir())
            leftovers += list((root / package / "build").glob("vox*.tmp"))
            if leftovers:
                raise RuntimeError(f"Package build left temporary files: {leftovers}")
            return result

        def success(result, message):
            status, text = result
            if status:
                raise RuntimeError(f"{message}: {text}")
            return text

        def failure(result, expected):
            status, text = result
            if status == 0 or expected not in text:
                raise RuntimeError(f"Expected build failure containing {expected!r}: {text}")

        def output(exe, expected):
            status, text = run_command([exe], root)
            if status or text != expected:
                raise RuntimeError(f"Unexpected output for {exe} ({status}): {text}")

        def build_output(package, exe, expected, *arguments):
            success(command(package, "build", *arguments), f"{package} build failed")
            output(exe, expected)

        app_manifest = manifest("app", "application")
        lib_manifest = manifest("lib")
        app_source = "module app; import std.console { print }; import lib; void main() { print(lib.value()); }"
        graph_source = "module app; import std.console { print }; import a; import b; void main() { print(a.value() + b.value()); }"
        app_file = "app/src/app/main.meo"
        write("app/meo.toml", manifest("app", "application", [("lib", "../lib")]))
        write(app_file, app_source)
        write("lib/meo.toml", lib_manifest)
        write("lib/src/lib/main.meo", "module lib; public int64 value() { return 42; }")
        exe = root / "app" / "build" / "app.exe"
        text = success(command("app", "build"), "Application build failed")
        if not exe.exists() or not any(Path(line).is_file() and os.path.samefile(line, exe)
                                       for line in text.splitlines()):
            raise RuntimeError(f"Application build did not report its executable: {text}")
        output(exe, "42")
        old = exe.read_bytes()
        write(app_file, 'module app; extern "C" int64 native(); void main() { unsafe { native(); } }')
        failure(command("app", "build"), "external functions require at least one --c-header")
        write(app_file, "module app; void main() { invalid; }")
        failure(command("app", "build"), "previous executable preserved")
        if exe.read_bytes() != old:
            raise RuntimeError("Failed build modified the previous executable")
        write(app_file, app_source)
        with exclusive_file(exe):
            failure(command("app", "build"), "cannot replace package executable")
        if exe.read_bytes() != old:
            raise RuntimeError("Failed package publication modified the previous executable")
        if list((root / "app" / "build").glob("meo-*")):
            raise RuntimeError("Failed package publication left private staging directories")
        write("lib/src/app/other.meo", "module app;")
        failure(command("app", "build"), "module 'app' is visible")
        (root / "lib" / "src" / "app" / "other.meo").unlink()
        write("lib/meo.toml", manifest("lib", deps=[("app", "../app")]))
        failure(command("app", "build"), "dependency cycle")
        write("lib/meo.toml", lib_manifest)
        success(command("lib", "build"), "Library build failed")
        write("app/meo.toml", app_manifest + "entry = '../lib/src/lib/main.meo'\n")
        failure(command("app", "build"), "entry must be")
        write("app/meo.toml", app_manifest)
        lock_path = root / "app" / "build" / ".meo-build.lock"
        with exclusive_file(lock_path):
            failure(command("app", "build"), "cannot lock package build")
        if lock_path.exists():
            lock_path.unlink()
        write("app/meo.toml", app_manifest + "entry = 'src/alternate/start.meo'\n")
        write("app/src/alternate/start.meo", "module alternate; import std.console { print }; void main() { print(7); }")
        build_output("app", exe, "7")
        write("app/src/alternate/aa.meo", "module alternate; #")
        write("app/src/alternate/start.meo", "module alternate; @")
        failure(command("app", "build"), "aa.meo")
        (root / "app" / "src" / "alternate" / "aa.meo").unlink()
        write("app/src/alternate/start.meo", "import std.console { print }; void main() { print(7); }")
        failure(command("app", "build"), "package source requires a module declaration")
        write("app/meo.toml", manifest("app", "application", [("lib", r"C:\absolute")]))
        failure(command("app", "build"), "must have a relative path")
        write("app/meo.toml", manifest("app", "application", [("wrong", "../lib")]))
        failure(command("app", "build"), "must match a library or source package name")
        previous = exe.read_bytes()
        write("app/meo.toml", app_manifest + "[dependencies]\nlib = { git = 'https://example.test/lib.git', tag = 'v1' }\n")
        failure(command("app", "build"), "missing, invalid or changed materialized source lock")
        if exe.read_bytes() != previous:
            raise RuntimeError("Unmaterialized Git dependency modified the previous executable")
        write("app/meo.toml", "[package]\nname = 'app'\nname = 'again'\nkind = 'application'\n")
        failure(command("app", "build"), "invalid TOML")
        write("app/meo.toml", manifest("app", "application", [("a", "../a"), ("b", "../b")]))
        write(app_file, graph_source)
        a_manifest = manifest("a", deps=[("first", "../first")])
        b_manifest = manifest("b", deps=[("second", "../second")])
        write("a/meo.toml", a_manifest)
        write("b/meo.toml", b_manifest)
        write("first/meo.toml", manifest("first"))
        write("second/meo.toml", manifest("second"))
        helper_source = "import helpers; public int64 value() { return helpers.number(); }"
        write("a/src/a/a.meo", "module a; " + helper_source)
        write("b/src/b/b.meo", "module b; " + helper_source)
        write("first/src/helpers/main.meo", "module helpers; public int64 number() { return 40; }")
        write("second/src/helpers/main.meo", "module helpers; public int64 number() { return 2; }")
        build_output("app", exe, "42")
        write(app_file, "module app; import std.console { print }; import helpers; void main() { print(helpers.number()); }")
        failure(command("app", "build"), "could not resolve module 'helpers'")
        write("common/meo.toml", manifest("common"))
        write("common/src/helpers/main.meo", "module helpers; public int64 number() { return 21; }")
        with junction(root / "common_alias", root / "common"):
            write("a/meo.toml", manifest("a", deps=[("common", "../common")]))
            write("b/meo.toml", manifest("b", deps=[("common", "../common_alias")]))
            write(app_file, graph_source)
            build_output("app", exe, "42")
            write("one/meo.toml", manifest("one"))
            write("two/meo.toml", manifest("two"))
            with junction(root / "one" / "src", root / "common" / "src"), \
                    junction(root / "two" / "src", root / "common" / "src"):
                write("a/meo.toml", manifest("a", deps=[("one", "../one")]))
                write("b/meo.toml", manifest("b", deps=[("two", "../two")]))
                build_output("app", exe, "42")
        write("a/meo.toml", a_manifest)
        write("b/meo.toml", b_manifest)
        write(app_file, graph_source)
        write("outside/hidden.meo", "module escape; public int64 value() { return 1; }")
        with junction(root / "app" / "src" / "escape", root / "outside"):
            write(app_file, "module app; import std.console { print }; import escape; void main() { print(escape.value()); }")
            failure(command("app", "build"), "escapes src")
        unicode = "m\u00e8o"
        write("unicode/meo.toml", manifest(unicode, "application"))
        write(f"unicode/src/{unicode}/main.meo", f"module {unicode}; import std.console {{ print }}; void main() {{ print(9); }}")
        build_output("unicode", root / "unicode" / "build" / (unicode + ".exe"), "9")
        unicode_parent = "paths-\U0001f30d"
        unicode_app = f"{unicode_parent}/app"
        unicode_lib = f"{unicode_parent}/library-\U0001f30d"
        write(f"{unicode_app}/meo.toml", manifest("app", "application", [("lib", "../library-\U0001f30d")]))
        write(f"{unicode_app}/src/app/main.meo", app_source)
        write(f"{unicode_lib}/meo.toml", lib_manifest)
        write(f"{unicode_lib}/src/lib/main.meo", "module lib; public int64 value() { return 42; }")
        unicode_exe = root / unicode_app / "build" / "app.exe"
        build_output(unicode_app, unicode_exe, "42")
        success(command(unicode_app, "update"), "Unicode package lockfile update failed")
        build_output(unicode_app, unicode_exe, "42", "--locked")
        write(app_file, graph_source)
        failure(command("app", "build", "--locked"), "meo.lock is missing")
        success(command("app", "update"), "Local graph update failed")
        lockfile = root / "app" / "meo.lock"
        locked = lockfile.read_text(encoding="utf-8")
        build_output("app", exe, "42", "--locked", "--offline")
        reordered = locked.replace('name = "app"\nkind = "application"', 'kind = "application"\nname = "app"')
        if reordered == locked:
            raise RuntimeError("Could not reorder lockfile test fields")
        write("app/meo.lock", reordered)
        success(command("app", "build", "--locked"), "Equivalent TOML lockfile was rejected")
        write("app/meo.lock", locked)
        write("a/src/a/a.meo", "module a; " + helper_source + " ")
        success(command("app", "build", "--locked"), "Local source edit failed")
        if lockfile.read_text(encoding="utf-8") != locked:
            raise RuntimeError("Local source edit changed the lockfile")
        a_updated = manifest("a", deps=[("first", "../first"), ("empty", "../empty")])
        write("a/meo.toml", a_updated)
        write("empty/meo.toml", manifest("empty"))
        (root / "empty" / "src").mkdir()
        failure(command("app", "build", "--locked"), "meo.lock is stale")
        if lockfile.read_text(encoding="utf-8") != locked:
            raise RuntimeError("Stale build changed the lockfile")
        success(command("app", "update"), "Updating changed graph failed")
        updated = lockfile.read_text(encoding="utf-8")
        failure(command("app", "update", "a.first"), "targeted dependency updates are not yet supported")
        if lockfile.read_text(encoding="utf-8") != updated:
            raise RuntimeError("Targeted update modified the lockfile")
        success(command("app", "update"), "Repeated local update failed")
        if lockfile.read_text(encoding="utf-8") != updated:
            raise RuntimeError("Repeated local update was not deterministic")
        write("a/meo.toml", manifest("a", deps=[("missing", "../missing")]))
        failure(command("app", "update"), "cannot access package directory")
        if lockfile.read_text(encoding="utf-8") != updated:
            raise RuntimeError("Failed update changed the lockfile")
        write("a/meo.toml", a_updated)
        write("app/meo.lock", "format = 1\nformat = 2\n")
        failure(command("app", "build", "--locked"), "invalid meo.lock")

        native_app = manifest("nativeapp", "application", [("a", "../nativea"), ("b", "../nativeb")])
        native_extra = "[native]\nheaders = ['native/api.h']\nlibraries = ['native/code.a']\n"
        native_a = manifest("a", deps=[("common", "../nativecommon")], extra=native_extra)
        native_b = manifest("b", deps=[("common", "../nativecommon")], extra=native_extra)
        native_common = manifest("common", extra="[native]\nlibraries = ['native/code.a']\n")
        for package, text in (("nativeapp", native_app), ("nativea", native_a),
                              ("nativeb", native_b), ("nativecommon", native_common)):
            write(package + "/meo.toml", text)
        write("nativeapp/src/nativeapp/main.meo", "module nativeapp; import std.console { print }; import a; import b; void main() { print(a.value() + b.value()); }")
        for name in ("a", "b"):
            write(f"native{name}/src/{name}/main.meo",
                  f'module {name}; extern "C" int64 native_{name}(); public int64 value() {{ unsafe {{ return native_{name}(); }} }}')
            write(f"native{name}/native/api.h", f"#include <stdint.h>\nint64_t native_{name}(void);\n")
        (root / "nativecommon" / "src").mkdir()
        for package, code in (("nativea", data["archiveA"]), ("nativeb", data["archiveB"]),
                              ("nativecommon", data["archiveCommon"])):
            folder = root / package / "native"
            write(package + "/native/code.c", code)
            if os.name == "nt":
                build_windows_coff_archive(compiler, folder / "code.c", folder / "code.a", root)
            else:
                success(run_command([cc, "-c", "-o", folder / "code.o", folder / "code.c"], root),
                        "Native fixture compile failed")
                success(run_command([ar, "rcs", folder / "code.a", folder / "code.o"], root),
                        "Native fixture archive failed")
        native_exe = root / "nativeapp" / "build" / "nativeapp.exe"
        build_output("nativeapp", native_exe, "42")
        success(command("nativeapp", "update"), "Native package lockfile update failed")
        write("nativea/meo.toml", native_a.replace("libraries = ['native/code.a']", "libraries = ['native/code.a', 'native/code.a']"))
        build_output("nativeapp", native_exe, "42", "--locked")
        write("nativea/meo.toml", native_a)
        native_old = native_exe.read_bytes()
        write("nativeb/src/b/main.meo", 'module b; extern "C" float64 native_a(); public int64 value() { return 1; }')
        failure(command("nativeapp", "build"), "conflicting external declarations for 'native_a'")
        write("nativeb/src/b/main.meo", 'module b; extern "C" int64 native_b(); public int64 value() { unsafe { return native_b(); } }')
        write("nativeb/native/api.h", "#include <stdint.h>\ndouble native_b(void);\n")
        failure(command("nativeapp", "build"), "C header signature validation failed")
        if native_exe.read_bytes() != native_old:
            raise RuntimeError("Failed native package build modified the previous executable")
        write("nativeb/native/api.h", "#include <stdint.h>\nint64_t native_b(void);\n")
        for old_path, new_path in (
            ("native/code.a", "../nativecommon/native/code.a"),
            ("native/code.a", str(root / "nativea" / "native" / "code.a")),
            ("native/api.h", "native/missing.h"),
        ):
            write("nativea/meo.toml", native_a.replace(old_path, new_path))
            failure(command("nativeapp", "build"), "must name a file inside the package")
        with junction(root / "nativea" / "external", root / "nativecommon" / "native"):
            write("nativea/meo.toml", native_a.replace("native/code.a", "external/code.a"))
            failure(command("nativeapp", "build"), "must name a file inside the package")
        write("nativea/meo.toml", native_a)
        write("nativeb/meo.toml", native_b.replace("libraries = ['native/code.a']", "libraries = []"))
        failure(command("nativeapp", "build"), "no explicitly supplied native library provides")
        write("nativeb/meo.toml", native_b)
        shutil.copyfile(root / "nativea" / "native" / "code.a", root / "nativea" / "native" / "duplicate.a")
        write("nativea/meo.toml", native_a.replace("libraries = ['native/code.a']", "libraries = ['native/code.a', 'native/duplicate.a']"))
        failure(command("nativeapp", "build"), "multiple explicitly supplied native libraries")
        write("nativea/meo.toml", native_a)

        write("nativedll/meo.toml", manifest("nativedll", "application", extra="[native]\nheaders = ['native/api.h']\nlibraries = ['native/api.dll']\n"))
        write("nativedll/src/nativedll/main.meo", data["dllSource"].replace(
            "void main() {", 'extern "C" c_size_t native_size_max(); '
            'extern "C" c_size_t native_size_echo(c_size_t valueData); void main() {').replace(
            "print(native_count(42));", 'print(native_count(42)); '
            'uint64 max = 18446744073709551615; '
            'print(native_size_echo(max) == native_size_max());'))
        write("nativedll/native/api.h", data["dllHeader"] +
              "size_t native_size_max(void);\nsize_t native_size_echo(size_t);\n")
        write("nativedll/native/api.c", data["dllProvider"] +
              "\n__declspec(dllexport) size_t native_size_max(void) { return SIZE_MAX; }\n"
              "__declspec(dllexport) size_t native_size_echo(size_t value) { return value; }\n")
        dll = root / "nativedll" / "native" / "api.dll"
        success(run_command([*clang, "-shared", "-o", dll, dll.with_suffix(".c")], root), "DLL fixture failed")
        success(command("nativedll", "build"), "DLL package build failed")
        deployed = root / "nativedll" / "build" / "api.dll"
        if deployed.exists():
            raise RuntimeError("DLL was unexpectedly deployed by package build")
        shutil.copyfile(dll, deployed)
        output(root / "nativedll" / "build" / "nativedll.exe", "5\n1\n66\n42\ntrue\n77\n1\n66")
        print("PASS package builds and failure handling", flush=True)


if __name__ == "__main__":
    main()
