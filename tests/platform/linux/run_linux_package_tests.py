#!/usr/bin/env python3
"""Verify Linux local package builds, lockfiles, paths, and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import fcntl
import os
import subprocess
import sys
import tempfile

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--asan", action="store_true", help="Build the package native probe with AddressSanitizer")
    args = parser.parse_args()
    compiler, clang, cc = args.compiler.resolve(), args.clang.resolve(), args.cc.resolve()
    env = dict(os.environ, MEO_CLANG=str(clang))
    for suite in (
        "stdlib/packages/package_independence_tests.py",
        "language/ownership/scoped_buffer_tests.py",
        "language/text/utf8_streaming_tests.py",
    ):
        subprocess.run([sys.executable, "-B", TESTS / suite,
                        "--compiler", compiler, "--cc", clang], check=True, timeout=300)
    with tempfile.TemporaryDirectory(prefix="meo-linux-package-") as directory:
        root = Path(directory)
        temporary = root / "temp"
        temporary.mkdir()
        env["TMPDIR"] = str(temporary)
        compile_probe = root / "package-compile-probe"
        flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-no-pie"] if args.asan else []
        subprocess.run([str(cc), "-std=c99", *flags, "-I", str(ROOT / "compiler" / "include"),
                        "-I", str(ROOT / "driver"),
                        "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(compile_probe),
                        str(ROOT / "tests" / "stdlib/packages/providers/package_compile_probe.c")], check=True)
        result = subprocess.run([str(compile_probe)], cwd=root, capture_output=True, text=True, timeout=30)
        if (result.returncode or "cannot finish generated C file" not in result.stderr or
                "cannot finish temporary declaration file" not in result.stderr):
            raise RuntimeError(f"Package compilation cleanup probe failed: {result.stderr}")
        path_probe = root / "package-path-probe"
        subprocess.run([str(cc), "-std=c99", *flags, "-I", str(ROOT / "compiler" / "include"),
                        "-I", str(ROOT / "driver"),
                        "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(path_probe),
                        str(ROOT / "tests" / "stdlib/packages/providers/package_path_probe.c")], check=True)
        subprocess.run([str(path_probe)], cwd=root, check=True, capture_output=True, timeout=30)

        def write(path, text):
            file = root / path
            file.parent.mkdir(parents=True, exist_ok=True)
            file.write_text(text, encoding="utf-8")

        def manifest(name, kind="library", deps=(), extra=""):
            result = f"[package]\nname = '{name}'\nkind = '{kind}'\n"
            if deps:
                result += "[dependencies]\n" + "".join(f"{key} = {{ path = '{value}' }}\n" for key, value in deps)
            return result + extra

        def run(package, *arguments, status=0, contains=None, environment=env):
            result = subprocess.run([str(compiler), *arguments], cwd=root / package, env=environment,
                                    capture_output=True, text=True, timeout=60)
            combined = result.stdout + result.stderr
            if result.returncode != status or (contains is not None and contains not in combined):
                raise RuntimeError(f"{package} {arguments}: exit {result.returncode}\n{combined}")
            leftovers = list((root / package / "build").glob(".meo-c-*.c"))
            leftovers += list((root / package / "build").glob("*.meo-??????"))
            leftovers += list((root / package).glob("meo.lock.tmp-*"))
            leftovers += list(Path(environment["TMPDIR"]).iterdir())
            if leftovers:
                raise RuntimeError(f"Package build left temporary files: {leftovers}")
            return result

        def output(path, expected, environment=None):
            result = subprocess.run([str(path)], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode or result.stdout != expected:
                raise RuntimeError(f"Unexpected package output: {result.stdout}{result.stderr}")

        app_manifest = manifest("app", "application", [("lib", "../lib")])
        lib_manifest = manifest("lib")
        app_source = "module app; import std.console { print }; import lib; void main() { print(lib.value()); }"
        write("app/meo.toml", app_manifest)
        write("app/src/app/main.meo", app_source)
        write("lib/meo.toml", lib_manifest)
        write("lib/src/lib/main.meo", "module lib; public int64 value() { return 42; }")
        exe = root / "app" / "build" / "app"
        run("app", "build", contains=str(exe))
        output(exe, "42\n")
        (root / "app" / "src" / "missing-link").symlink_to(root / "missing")
        (root / "app" / "src" / "app" / "directory.meo").mkdir()
        (root / "app" / "src" / "app" / "missing.meo").symlink_to(root / "missing")
        run("app", "build")
        output(exe, "42\n")
        original = exe.read_bytes()
        write("app/src/app/main.meo", "module app; void main() { invalid; }")
        run("app", "build", status=1, contains="previous executable preserved")
        if exe.read_bytes() != original:
            raise RuntimeError("Failed package build replaced the executable")
        write("app/src/app/main.meo", app_source)
        broken_env = dict(env, MEO_CLANG=str(root / "missing-clang"))
        run("app", "build", status=1, contains="could not start Clang", environment=broken_env)
        if exe.read_bytes() != original:
            raise RuntimeError("Backend failure replaced the executable")
        invalid_directory = os.fsencode(root / "app" / "src") + b"/bad-\xff"
        os.mkdir(invalid_directory)
        try:
            run("app", "build", status=1, contains="cannot discover modules")
            if exe.read_bytes() != original:
                raise RuntimeError("Invalid UTF-8 path replaced the executable")
        finally:
            os.rmdir(invalid_directory)
        lock_path = root / "app" / "build" / ".meo-build.lock"
        with lock_path.open("r+") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            run("app", "build", status=1, contains="cannot lock package build")
        lock_path.unlink()
        write("lock-target", "untouched")
        lock_path.symlink_to(root / "lock-target")
        run("app", "build", status=1, contains="cannot lock package build")
        if (root / "lock-target").read_text(encoding="utf-8") != "untouched":
            raise RuntimeError("Package build modified the lock symlink target")
        lock_path.unlink()
        write("lib/src/app/collision.meo", "module app;")
        run("app", "build", status=1, contains="module 'app' is visible")
        (root / "lib" / "src" / "app" / "collision.meo").unlink()
        write("lib/meo.toml", manifest("lib", deps=[("app", "../app")]))
        run("app", "build", status=1, contains="dependency cycle")
        write("lib/meo.toml", lib_manifest)
        run("lib", "build")
        write("common/meo.toml", manifest("common"))
        write("common/src/common/main.meo", "module common; public int64 value() { return 42; }")
        write("lib/meo.toml", manifest("lib", deps=[("common", "../common")]))
        write("lib/src/lib/main.meo", "module lib; import common; public int64 value() { return common.value(); }")
        run("app", "build")
        output(exe, "42\n")
        write("app/src/app/main.meo", "module app; import std.console { print }; import common; void main() { print(common.value()); }")
        run("app", "build", status=1, contains="could not resolve module 'common'")
        write("app/src/app/main.meo", app_source)
        write("lib/meo.toml", lib_manifest)
        write("lib/src/lib/main.meo", "module lib; public int64 value() { return 42; }")
        write("app/src/app/main.meo", "module app; class Item {} void main() { own Set<weak Item> items = new Set<weak Item>(); }")
        run("app", "build", "--no-weak-sets", status=1, contains="weak sets are disabled")
        write("app/src/app/main.meo", app_source)
        run("app", "build", "--locked", status=1, contains="meo.lock is missing")
        run("app", "update", contains="updated meo.lock")
        lockfile = root / "app" / "meo.lock"
        mask = os.umask(0)
        os.umask(mask)
        if lockfile.stat().st_mode & 0o777 != 0o666 & ~mask:
            raise RuntimeError("Lockfile permissions do not respect umask")
        locked = lockfile.read_text(encoding="utf-8")
        run("app", "build", "--locked", "--offline")
        output(exe, "42\n")
        reordered = locked.replace('name = "app"\nkind = "application"', 'kind = "application"\nname = "app"')
        if reordered == locked:
            raise RuntimeError("Could not reorder lockfile fields")
        lockfile.write_text(reordered, encoding="utf-8")
        run("app", "build", "--locked")
        lockfile.write_text(locked, encoding="utf-8")
        write("empty/meo.toml", manifest("empty"))
        (root / "empty" / "src").mkdir()
        write("lib/meo.toml", manifest("lib", deps=[("empty", "../empty")]))
        run("app", "build", status=1, contains="meo.lock is stale")
        if lockfile.read_text(encoding="utf-8") != locked:
            raise RuntimeError("Stale build modified the lockfile")
        run("app", "update")
        updated = lockfile.read_bytes()
        run("app", "update", "lib.empty", status=1, contains="targeted dependency updates")
        if lockfile.read_bytes() != updated:
            raise RuntimeError("Failed update modified the lockfile")
        run("app", "update")
        if lockfile.read_bytes() != updated:
            raise RuntimeError("Lockfile update was not deterministic")
        lockfile.write_text("format = 1\nformat = 2\n", encoding="utf-8")
        run("app", "build", "--locked", status=1, contains="invalid meo.lock")
        lockfile.unlink()
        write("lib/meo.toml", lib_manifest)
        outside = root / "outside"
        outside.mkdir()
        (outside / "external.meo").write_text("module escape; public int64 value() { return 1; }", encoding="utf-8")
        (root / "app" / "src" / "escape").symlink_to(outside, target_is_directory=True)
        write("app/src/app/main.meo", "module app; import std.console { print }; import escape; void main() { print(escape.value()); }")
        run("app", "build", status=1, contains="escapes src")
        (root / "app" / "src" / "escape").unlink()
        write("app/src/app/main.meo", app_source)
        write("app/meo.toml", manifest("app", "application", extra="entry = '../lib/src/lib/main.meo'\n"))
        run("app", "build", status=1, contains="entry must be")
        write("app/meo.toml", manifest("app", "application", extra="entry = 'src/./alternate/start.meo'\n"))
        write("app/src/alternate/start.meo", "module alternate; import std.console { print }; void main() { print(7); }")
        run("app", "build")
        output(exe, "7\n")
        # Keep the external reachable for both missing-header diagnostics.
        write("app/src/app/main.meo", 'module app; extern "C" int64 external_function(); '
              'void main() { unsafe { external_function(); } }')
        write("app/meo.toml", manifest("app", "application", extra="[native]\nheaders = ['api.h']\n"))
        run("app", "build", status=1, contains="must name a file inside the package")
        write("app/meo.toml", manifest("app", "application"))
        run("app", "build", status=1, contains="require at least one --c-header")

        def archive(package, name, code):
            write(f"{package}/{name}.c", code)
            directory = root / package
            subprocess.run([str(cc), "-std=c99", "-c", "-o", str(directory / f"{name}.o"),
                            str(directory / f"{name}.c")], check=True, capture_output=True, timeout=60)
            subprocess.run(["ar", "rcs", str(directory / f"{name}.a"), str(directory / f"{name}.o")],
                           check=True, capture_output=True, timeout=60)

        native_app = manifest("nativeapp", "application", [("left", "../left"), ("right", "../right")])
        left_manifest = manifest("left", deps=[("common", "../nativecommon")],
                                 extra="[native]\nlibraries = ['left.a', 'left-alias.a']\n")
        right_manifest = manifest("right", deps=[("common", "../nativecommon")],
                                  extra="[native]\nlibraries = ['right.a']\n")
        common_manifest = manifest("common", extra="[native]\nheaders = ['api.h', './api.h']\n"
                                   "libraries = ['common.a']\n")
        write("nativeapp/meo.toml", native_app)
        write("nativeapp/src/nativeapp/main.meo",
              'module nativeapp; import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
              'void main() { unsafe { print(add(1, 2)); } }')
        for package, text in (("left", left_manifest), ("right", right_manifest),
                              ("nativecommon", common_manifest)):
            write(f"{package}/meo.toml", text)
            (root / package / "src").mkdir(parents=True, exist_ok=True)
        write("nativecommon/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        write("nativecommon/other.h", "")
        archive("left", "left", "#include <stdint.h>\nextern int64_t helper(void);\n"
                "int64_t add(int64_t a, int64_t b) { return a + b + helper(); }\n")
        os.link(root / "left" / "left.a", root / "left" / "left-alias.a")
        archive("right", "right", "#include <stdint.h>\nextern int64_t common_value(void);\n"
                "int64_t helper(void) { return common_value(); }\n")
        archive("nativecommon", "common", "#include <stdint.h>\nint64_t common_value(void) { return 7; }\n")
        (root / "nativecommon" / "lib.a").write_bytes((root / "nativecommon" / "common.a").read_bytes())
        probe = root / "package-native-probe"
        flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-no-pie"] if args.asan else []
        subprocess.run([str(cc), "-std=c99", *flags, "-I", str(ROOT / "compiler" / "include"),
                        "-I", str(ROOT / "driver"),
                        "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(probe),
                        str(ROOT / "tests" / "platform/linux/providers/linux_package_native_probe.c")],
                       check=True, capture_output=True, timeout=60)

        def run_probe(failure):
            result = subprocess.run([str(probe), str(root / "nativecommon"), str(failure)],
                                    capture_output=True, text=True, timeout=60)
            if result.returncode:
                raise RuntimeError(f"Package native allocation probe failed: {result.stderr}")
            return tuple(map(int, result.stdout.split()))

        succeeded, attempts = run_probe(0)
        if not succeeded or not attempts:
            raise RuntimeError("Package native allocation probe did not exercise collection")
        for failure in range(1, attempts + 1):
            if run_probe(failure)[0]:
                raise RuntimeError(f"Package native allocation failure {failure} was not propagated")
        native_exe = root / "nativeapp" / "build" / "nativeapp"
        native_tmp = root / "native-temp"
        native_tmp.mkdir()
        native_env = dict(env, TMPDIR=str(native_tmp))
        run("nativeapp", "build", environment=native_env)
        output(native_exe, "10\n")
        original_native = native_exe.read_bytes()

        def native_failure(expected):
            run("nativeapp", "build", status=1, contains=expected, environment=native_env)
            if native_exe.read_bytes() != original_native:
                raise RuntimeError("Failed package native build replaced the executable")
            if list(native_tmp.iterdir()):
                raise RuntimeError("Package native build left temporary files")

        for path in ("missing.h", "../nativecommon/api.h", str(root / "nativecommon" / "api.h"), "src"):
            write("nativeapp/meo.toml", native_app + f"[native]\nheaders = ['{path}']\n")
            native_failure("must name a file inside the package")
        (root / "nativeapp" / "outside.h").symlink_to(root / "nativecommon" / "api.h")
        write("nativeapp/meo.toml", native_app + "[native]\nheaders = ['outside.h']\n")
        native_failure("must name a file inside the package")
        (root / "nativeapp" / "outside.a").symlink_to(root / "left" / "left.a")
        write("nativeapp/meo.toml", native_app + "[native]\nlibraries = ['outside.a']\n")
        native_failure("must name a file inside the package")
        write("nativeapp/meo.toml", native_app)
        archive("right", "conflict", "#include <stdint.h>\n"
                "int64_t add(int64_t a, int64_t b) { return a + b; }\n")
        write("right/meo.toml", manifest("right", deps=[("common", "../nativecommon")],
                                        extra="[native]\nlibraries = ['right.a', 'conflict.a']\n"))
        native_failure("multiple explicitly supplied native libraries provide")
        write("right/meo.toml", right_manifest)
        write("left/meo.toml", manifest("left", deps=[("common", "../nativecommon")]))
        native_failure("no explicitly supplied native library provides")
        shared_source, shared_library = root / "nativeapp" / "provider.c", root / "nativeapp" / "provider.so"
        shared_source.write_text("#include <stdint.h>\nint64_t add(int64_t a,int64_t b) { return a+b; }\n",
                                 encoding="utf-8")
        subprocess.run([str(cc), "-shared", "-o", str(shared_library), str(shared_source)],
                       check=True, capture_output=True, timeout=60)
        write("nativeapp/meo.toml", native_app + "[native]\nlibraries = ['provider.so']\n")
        run("nativeapp", "build", environment=native_env)
        output(native_exe, "3\n", dict(env, LD_LIBRARY_PATH=str(root / "nativeapp"), LD_PRELOAD=""))
        original_native = native_exe.read_bytes()
        write("nativeapp/meo.toml", native_app)
        write("left/meo.toml", left_manifest)
        write("nativecommon/api.h", "#include <stdint.h>\ndouble add(int64_t, int64_t);\n")
        native_failure("C header")
        write("nativecommon/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        fail_backend = root / "fail-native-link"
        fail_backend.write_text("#!/bin/sh\nfor arg in \"$@\"; do\n"
                                "  if [ \"$arg\" = -r ]; then echo forced-link-failure >&2; exit 1; fi\n"
                                "done\nexec \"$MEO_REAL_BACKEND\" \"$@\"\n", encoding="utf-8")
        fail_backend.chmod(0o700)
        failing_env = dict(native_env, MEO_CLANG=str(fail_backend), MEO_REAL_BACKEND=str(clang))
        run("nativeapp", "build", status=1, contains="forced-link-failure", environment=failing_env)
        if native_exe.read_bytes() != original_native or list(native_tmp.iterdir()):
            raise RuntimeError("Failed package native link did not preserve output and clean up")
        archive("nativeapp", "start", "__attribute__((weak)) void _start(void) {}\n")
        write("nativeapp/start.h", "void _start(void);\n")
        write("nativeapp/meo.toml", native_app +
              "[native]\nheaders = ['start.h']\nlibraries = ['start.a']\n")
        write("nativeapp/src/nativeapp/main.meo",
              'module nativeapp; extern "C" void _start(); void main() { unsafe { _start(); } }')
        native_failure("could not verify native symbol providers")
        write("nativeapp/meo.toml", native_app)
        write("nativeapp/src/nativeapp/main.meo",
              'module nativeapp; import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
              'void main() { unsafe { print(add(1, 2)); } }')
        write("nativecommon/api mèo.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        write("nativecommon/meo.toml", manifest("common",
              extra="[native]\nheaders = ['api mèo.h']\nlibraries = ['common.a']\n"))
        run("nativeapp", "build", environment=native_env)
        output(native_exe, "10\n")
        if list(native_tmp.iterdir()):
            raise RuntimeError("Successful package native build left temporary files")
        unicode = "mèo"
        write("unicode/meo.toml", manifest(unicode, "application"))
        write(f"unicode/src/{unicode}/main.meo", f"module {unicode}; import std.console {{ print }}; void main() {{ print(9); }}")
        run("unicode", "build")
        output(root / "unicode" / "build" / unicode, "9\n")
        unicode_parent = "paths-\U0001f30d"
        unicode_app = f"{unicode_parent}/app"
        unicode_lib = f"{unicode_parent}/library-\U0001f30d"
        write(f"{unicode_app}/meo.toml",
              manifest("app", "application", [("lib", "../library-\U0001f30d")]))
        write(f"{unicode_app}/src/app/main.meo", app_source)
        write(f"{unicode_lib}/meo.toml", lib_manifest)
        write(f"{unicode_lib}/src/lib/main.meo", "module lib; public int64 value() { return 42; }")
        unicode_exe = root / unicode_app / "build" / "app"
        run(unicode_app, "build")
        output(unicode_exe, "42\n")
        run(unicode_app, "update")
        run(unicode_app, "build", "--locked")
        output(unicode_exe, "42\n")
        print(f"PASS Linux package graphs, native linking, and {attempts} path allocation failures")
        subprocess.run([sys.executable, str(ROOT / "tests" / "stdlib/packages/library_package_tests.py"),
                        "--compiler", str(compiler), "--cc", str(cc), "--clang", str(clang)], check=True)


if __name__ == "__main__":
    main()
