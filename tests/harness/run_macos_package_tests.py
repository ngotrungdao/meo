#!/usr/bin/env python3
"""Verify macOS package builds, standalone libraries, and native dependencies."""

import argparse
import fcntl
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "fixtures"))
from abi_v2_tests import (BASELINE, check_versions, compile_clients,
                          exercise_additive_binary_upgrade, run_clients)


def dylib_exports(path):
    result = subprocess.run(["nm", "-gjU", str(path)], check=True, capture_output=True,
                            text=True, timeout=30)
    return {name[1:] if name.startswith("_") else name
            for name in result.stdout.splitlines()}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--reference-cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc, clang = args.compiler.resolve(), args.cc.resolve(), args.reference_cc.resolve()
    unsafe = "--allow-unsafe-macos-native-snapshots"
    subprocess.run([sys.executable, "-B", str(ROOT / "tests" / "fixtures" / "library_stage_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   check=True, timeout=300)
    for suite in ("package_independence", "scoped_buffer", "utf8_streaming"):
        subprocess.run([sys.executable, "-B", ROOT / f"tests/fixtures/{suite}_tests.py",
                        "--compiler", compiler, "--cc", clang], check=True, timeout=300)
    with tempfile.TemporaryDirectory(prefix="vo4-macos-package-", dir="/tmp") as directory:
        root = Path(directory)
        project = root / "project café;$(touch injected)"
        temporary = root / "tmp"
        temporary.mkdir()
        env = dict(os.environ, VO4_CLANG=str(clang), TMPDIR=str(temporary))
        for name in ("package_compile_probe", "package_path_probe"):
            probe = root / name
            subprocess.run([str(cc), "-std=c99", "-I", str(ROOT / "compiler" / "include"),
                            "-I", str(ROOT / "compiler" / "src" / "driver"),
                            "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(probe),
                            str(ROOT / "tests" / "fixtures" / f"{name}.c"), "-liconv"],
                           check=True, capture_output=True, timeout=60)
            subprocess.run([str(probe)], cwd=root, check=True, capture_output=True, timeout=30)

        def write(path, text):
            path = project / path
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

        def run(package, *arguments, status=0, contains=None, environment=env, executable_compiler=compiler):
            result = subprocess.run([str(executable_compiler), *arguments], cwd=project / package, env=environment,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{package} {arguments}: exit {result.returncode}\n{text}")
            leftovers = list((project / package / "build").glob(".vo4-c-*.c"))
            leftovers += list((project / package / "build").glob(".vo4-library-*"))
            leftovers += list((project / package / "build").glob("*.vo4-??????"))
            leftovers += list((project / package).glob("vo4.lock.tmp-*"))
            leftovers += list(temporary.iterdir())
            if leftovers:
                raise RuntimeError(f"Package build left temporary files: {leftovers}")
            return result

        def execute(executable, expected):
            result = subprocess.run([str(executable)], cwd=root, env=env, capture_output=True,
                                    text=True, timeout=30)
            if result.returncode or result.stdout != expected:
                raise RuntimeError(f"Unexpected package output: {result.stdout}{result.stderr}")

        app_manifest = ("[package]\nname = 'app'\nkind = 'application'\n"
                        "[dependencies]\nlib = { path = '../lib' }\n")
        lib_manifest = "[package]\nname = 'lib'\nkind = 'library'\n"
        app_source = "module app; import std.console { print }; import lib; void main() { print(lib.value()); }"
        lib_source = "module lib; public int64 value() { return 42; }"
        write("app/vo4.toml", app_manifest)
        write("app/src/app/main.vo4", app_source)
        write("lib/vo4.toml", lib_manifest)
        write("lib/src/lib/main.vo4", lib_source)
        executable = project / "app" / "build" / "app"
        run("app", "build", contains=str(executable))
        execute(executable, "42\n")
        pinned = "--require-pinned-native-libraries"
        run("app", "build", pinned)
        execute(executable, "42\n")
        run("app", "build", pinned, unsafe, contains="unsafe native snapshots have been removed")
        if (root / "injected").exists():
            raise RuntimeError("Package path was interpreted as a shell command")
        original = executable.read_bytes()
        write("app/src/app/main.vo4", "module app; void main() { invalid; }")
        run("app", "build", status=1, contains="previous executable preserved")
        if executable.read_bytes() != original:
            raise RuntimeError("Invalid source replaced the previous executable")
        write("app/src/app/main.vo4", app_source)
        run("app", "build", status=1, contains="could not start Clang",
            environment=dict(env, VO4_CLANG=str(root / "missing-clang")))
        if executable.read_bytes() != original:
            raise RuntimeError("Backend failure replaced the previous executable")
        run("app", "build", "--locked", status=1, contains="vo4.lock is missing")
        run("app", "update", contains="updated vo4.lock")
        run("app", "build", "--locked", "--offline")
        lockfile = project / "app" / "vo4.lock"
        locked = lockfile.read_bytes()
        write("lib/vo4.toml", lib_manifest + "[dependencies]\nextra = { path = '../extra' }\n")
        write("extra/vo4.toml", "[package]\nname = 'extra'\nkind = 'library'\n")
        (project / "extra" / "src").mkdir()
        run("app", "build", "--locked", status=1, contains="vo4.lock is stale")
        if lockfile.read_bytes() != locked:
            raise RuntimeError("Stale build modified the lockfile")
        write("lib/vo4.toml", lib_manifest)
        lock_path = project / "app" / "build" / ".vo4-build.lock"
        with lock_path.open("r+") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            run("app", "build", status=1, contains="cannot lock package build")
        lock_path.unlink()
        write("lock-target", "untouched")
        lock_path.symlink_to(project / "lock-target")
        run("app", "build", status=1, contains="cannot lock package build")
        if (project / "lock-target").read_text(encoding="utf-8") != "untouched":
            raise RuntimeError("Package lock followed a symbolic link")
        lock_path.unlink()
        first_bundle = Path(run("lib", "build").stdout.strip())
        first_library, first_header = first_bundle / "liblib.dylib", first_bundle / "lib.h"
        original_library = first_library.read_bytes(), first_header.read_bytes()
        run("lib", "build", pinned)
        second_bundle = Path(run("lib", "build").stdout.strip())
        if first_bundle == second_bundle or (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Rebuilding changed the previous library bundle")
        run("lib", "build", status=1, contains="previous bundles preserved",
            environment=dict(env, VO4_CLANG=str(root / "missing-clang")))
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Library backend failure changed a previous bundle")
        write("lib/src/lib/main.vo4", "module lib; invalid;")
        run("lib", "build", status=1, contains="previous bundles preserved")
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Invalid source changed a previous library bundle")
        write("lib/src/lib/main.vo4", lib_source)

        baseline_objects = compile_clients(root, clang, clang, env)
        baseline_source = (BASELINE / "exports.vo4").read_text(encoding="utf-8")
        write("baseline/vo4.toml", "[package]\nname = 'exports'\nkind = 'library'\n")
        write("baseline/src/exports/main.vo4", baseline_source)
        baseline_bundle = Path(run("baseline", "build").stdout.strip())
        baseline_library = baseline_bundle / "libexports.dylib"
        original_baseline_bytes = baseline_library.read_bytes()
        run_clients(root, baseline_objects, baseline_library, env, "macos")
        check_versions(root, clang, baseline_library, env, "macos")
        changed = baseline_source.replace("return v_a + v_b;", "return v_a + v_b + 1;")
        if changed == baseline_source:
            raise RuntimeError("Baseline negative control did not alter the source")
        write("baseline/src/exports/main.vo4", changed)
        bad_bundle = Path(run("baseline", "build").stdout.strip())
        run_clients(root, baseline_objects, bad_bundle / baseline_library.name, env, "macos", negative=True)
        original_exports = dylib_exports(baseline_library)
        added_symbol = "vo4_p7_exports_additive"
        additive_source = baseline_source + (
            '\nexport "C" int64 additive(int64 v_value) { return v_value + 77; }\n')

        def build_additive_library():
            write("baseline/src/exports/main.vo4", additive_source)
            return Path(run("baseline", "build").stdout.strip()) / baseline_library.name

        exercise_additive_binary_upgrade(
            root, baseline_objects, baseline_library, build_additive_library, env,
            "macos", original_exports, added_symbol, dylib_exports)
        if baseline_library.read_bytes() != original_baseline_bytes:
            raise RuntimeError("The original ABI library changed during additive upgrade validation")

        write("exports/vo4.toml", "[package]\nname = 'exports'\nkind = 'library'\n")
        write("exports/src/exports/main.vo4",
              (ROOT / "tests" / "fixtures" / "c_exports.vo4").read_text(encoding="utf-8"))
        export_bundle = Path(run("exports", "build").stdout.strip())
        export_library = export_bundle / "libexports.dylib"
        for fixture in ("c_export_consumer.c", "c_export_threads_consumer.c"):
            consumer = root / Path(fixture).stem
            version = ['-DVO4_TEST_HEADER="exports.h"'] if fixture == "c_export_consumer.c" else []
            subprocess.run([str(clang), "-std=c99", *version, "-I", str(export_bundle), "-o", str(consumer),
                            str(ROOT / "tests" / "fixtures" / fixture), "-pthread"],
                           check=True, capture_output=True, timeout=60)
            result = subprocess.run([str(consumer), str(export_library)], cwd=root, env=env,
                                    check=True, capture_output=True, text=True, timeout=60)
            if "PASS C consumer:" not in result.stdout:
                raise RuntimeError(f"Unexpected C consumer output: {result.stdout}{result.stderr}")
        linked_export = root / "c-export-linked"
        # Resolve the library's @rpath install name without a dyld environment override.
        subprocess.run([str(clang), "-std=c11", '-DVO4_TEST_HEADER="exports.h"',
                        "-I", str(export_bundle), "-o", str(linked_export),
                        str(ROOT / "tests" / "fixtures" / "c_export_link_consumer.c"),
                        str(export_library), "-Xlinker", "-rpath", "-Xlinker",
                        str(export_bundle)], check=True, capture_output=True, timeout=60)
        subprocess.run([str(linked_export)], cwd=root, env=env, check=True, capture_output=True, timeout=60)
        cpp_export = root / "cpp-export-linked"
        subprocess.run([str(clang), "-std=c++11", "-I", str(export_bundle), "-o", str(cpp_export),
                        str(ROOT / "tests" / "fixtures" / "c_export_header_cpp.cpp"),
                        str(export_library), "-Xlinker", "-rpath", "-Xlinker", str(export_bundle)],
                       check=True, capture_output=True, timeout=60)
        subprocess.run([str(cpp_export)], cwd=root, env=env, check=True, capture_output=True, timeout=60)

        write("lib/src/lib/main.vo4", 'module lib; public export "C" int64 value() { return 42; }')
        write("scoped/vo4.toml", "[package]\nname = 'scoped'\nkind = 'library'\n"
              "[dependencies]\nlib = { path = '../lib' }\n")
        write("scoped/src/scoped/main.vo4",
              'module scoped; import lib; export "C" int64 value() { return lib.value(); }')
        scoped_bundle = Path(run("scoped", "build").stdout.strip())
        scoped_names = set(subprocess.run(["nm", "-gjU", str(scoped_bundle / "libscoped.dylib")],
                                          check=True, capture_output=True, text=True, timeout=30).stdout.splitlines())
        expected_scoped = {"_vo4_p6_scoped_" + name for name in
                           ("abi_version", "context_create", "context_destroy", "last_error",
                            "last_error_message", "buffer_release", "value")}
        if scoped_names != expected_scoped:
            raise RuntimeError(f"Dependency exports leaked into the library ABI: {scoped_names ^ expected_scoped}")
        write("lib/src/lib/main.vo4", lib_source)

        evil = root / "extra.c"
        evil.write_text("int vo4_p3_lib_unexpected(void) { return 7; }\n", encoding="utf-8")
        unisolated_backend = root / "unisolated-backend"
        unisolated_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            "args = sys.argv[1:]\n"
            "if '-dynamiclib' in args:\n"
            "    i = args.index('-exported_symbols_list')\n"
            "    del args[i-1:i+3]\n"
            "    args.remove('-fvisibility=hidden')\n"
            f"    args.append({str(evil)!r})\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + args)\n", encoding="utf-8")
        unisolated_backend.chmod(0o755)
        run("lib", "build", status=1, contains="could not verify macOS library exports",
            environment=dict(env, VO4_CLANG=str(unisolated_backend)))
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Unexpected exports changed a previous library bundle")
        malformed_backend = root / "malformed-backend"
        malformed_backend.write_text(
            f"#!{sys.executable}\n"
            "import pathlib, struct, subprocess, sys\n"
            "args = sys.argv[1:]\n"
            f"status = subprocess.call([{str(clang)!r}, *args])\n"
            "if status or '-dynamiclib' not in args: sys.exit(status)\n"
            "path = pathlib.Path(args[args.index('-o') + 1])\n"
            "data = bytearray(path.read_bytes())\n"
            "u32 = lambda p: struct.unpack_from('<I', data, p)[0]\n"
            "position = 32\n"
            "for _ in range(u32(16)):\n"
            "    kind, length = u32(position), u32(position + 4)\n"
            "    if kind in (0x80000033, 0x80000022):\n"
            "        offset = u32(position + (8 if kind == 0x80000033 else 40))\n"
            "        data[offset] = 0xff\n"
            "        path.write_bytes(data)\n"
            "        sys.exit(0)\n"
            "    position += length\n"
            "sys.exit(1)\n", encoding="utf-8")
        malformed_backend.chmod(0o755)
        run("lib", "build", status=1, contains="could not verify macOS library exports",
            environment=dict(env, VO4_CLANG=str(malformed_backend)))
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Malformed Mach-O changed a previous library bundle")
        write("app/src/app/main.vo4",
              "module app; class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }")
        run("app", "build", "--no-weak-sets", status=1, contains="weak sets are disabled")
        write("app/src/app/main.vo4", app_source)

        write("lib/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        write("lib/provider.c", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n"
              "int vo4_p3_lib_unexpected(void) { return 7; }\n")
        provider = project / "lib" / "provider.dylib"
        subprocess.run([str(clang), "-dynamiclib", "-o", str(provider), str(project / "lib" / "provider.c")],
                       check=True, capture_output=True, timeout=60)
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.vo4",
              'module lib; extern "C" int64 add(int64 v_a, int64 v_b); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        lockfile.unlink()
        run("app", "build")
        execute(executable, "3\n")
        no_snapshot_backend = root / "no-snapshot-backend"
        no_snapshot_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            "if '-c' not in sys.argv and any(arg.startswith('/dev/fd/') for arg in sys.argv):\n"
            "    sys.exit(10)\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n", encoding="utf-8")
        no_snapshot_backend.chmod(0o755)
        for package in ("app", "lib"):
            run(package, "build", unsafe, contains="unsafe native snapshots have been removed",
                environment=dict(env, VO4_CLANG=str(no_snapshot_backend)))
        execute(executable, "3\n")
        prior_executable = executable.read_bytes()
        for package in ("app", "lib"):
            for options in ([], [unsafe]):
                run(package, "build", pinned, *options, status=1,
                    contains="macOS runtime identity pinning for native libraries is not available")
                if executable.read_bytes() != prior_executable or (
                        first_library.read_bytes(), first_header.read_bytes()) != original_library:
                    raise RuntimeError("Rejected runtime identity requirement changed previous package output")
        object_file, archive = project / "lib" / "provider.o", project / "lib" / "provider.a"
        subprocess.run([str(clang), "-c", str(project / "lib" / "provider.c"), "-o", str(object_file)],
                       check=True, capture_output=True, timeout=60)
        subprocess.run(["ar", "rcs", str(archive), str(object_file)], check=True, capture_output=True, timeout=60)
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h']\nlibraries = ['provider.a']\n")
        previous_native_binary = executable.read_bytes()
        for package in ("app", "lib"):
            for flags in ((), (unsafe,)):
                run(package, "build", *flags, status=1,
                    contains="macOS static archive inputs are not supported for linking yet")
                if executable.read_bytes() != previous_native_binary or (
                        first_library.read_bytes(), first_header.read_bytes()) != original_library:
                    raise RuntimeError("Rejected static archive changed previous package output")
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.vo4",
              'module lib; extern "C" int64 add(int64 v_a, int64 v_b); '
              'export "C" int64 value() { unsafe { return add(1, 2); } }')
        native_bundle = Path(run("lib", "build").stdout.strip())
        native_library = native_bundle / "liblib.dylib"
        native_consumer = root / "native-consumer.c"
        native_consumer.write_text(
            '#include "lib.h"\n'
            'int main(void) { vo4_context *c = 0; int64_t value = 0; '
            'if (vo4_p3_lib_context_create(&c) || vo4_p3_lib_value(c, &value) || value != 3) return 1; '
            'return vo4_p3_lib_context_destroy(c) != VO4_OK; }\n', encoding="utf-8")
        native_executable = root / "native-consumer"
        subprocess.run([str(clang), "-std=c99", "-I", str(native_bundle), "-o", str(native_executable),
                        str(native_consumer), str(native_library), "-Xlinker", "-rpath", "-Xlinker",
                        str(native_bundle)], check=True, capture_output=True, timeout=60)
        execute(native_executable, "")
        native_names = set(subprocess.run(["nm", "-gjU", str(native_library)], check=True, capture_output=True,
                                          text=True, timeout=30).stdout.splitlines())
        expected_names = {"_vo4_p3_lib_" + name for name in
                          ("abi_version", "context_create", "context_destroy", "last_error",
                           "last_error_message", "buffer_release", "value")}
        if native_names != expected_names:
            raise RuntimeError(f"Native provider leaked exports: {native_names ^ expected_names}")
        retained = native_library.read_bytes(), (native_bundle / "lib.h").read_bytes()
        collision = project / "lib" / "collision.dylib"
        subprocess.run([str(clang), "-dynamiclib", "-install_name", "@rpath/liblib.dylib", "-o",
                        str(collision), str(project / "lib" / "provider.c")],
                       check=True, capture_output=True, timeout=60)
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h']\nlibraries = ['collision.dylib']\n")
        run("lib", "build", status=1, contains="conflicts with the output library")
        if (native_library.read_bytes(), (native_bundle / "lib.h").read_bytes()) != retained:
            raise RuntimeError("Conflicting provider changed a previous library bundle")
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.vo4",
              'module lib; extern "C" int64 add(int64 v_a, int64 v_b); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        wrapper = root / "clang-probe"
        wrapper.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            f"original = {str(ROOT / 'compiler' / 'src' / 'driver' / 'cli' / 'main_macos.c')!r}\n"
            f"replacement = {str(ROOT / 'tests' / 'fixtures' / 'macos_driver_allocation_probe.c')!r}\n"
            f"package = {str(ROOT / 'compiler' / 'src' / 'driver' / 'host' / 'macos' / 'package_macos.c')!r}\n"
            f"image = {str(ROOT / 'compiler' / 'src' / 'driver' / 'host' / 'macos' / 'native_macos_image.c')!r}\n"
            f"dylib = {str(ROOT / 'compiler' / 'src' / 'driver' / 'native' / 'macho64' / 'native_macho_dylib.c')!r}\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}, '-fsanitize=address', '-fno-omit-frame-pointer']"
            " + [replacement if arg == original else arg for arg in sys.argv[1:]"
            " if arg not in (package, image, dylib)])\n",
            encoding="utf-8")
        wrapper.chmod(0o755)
        probe_compiler = root / "vo4c-allocation-probe"
        subprocess.run([sys.executable, str(ROOT / "scripts" / "build.py"), "--clang", str(wrapper),
                        "--output", str(probe_compiler)], check=True, capture_output=True, timeout=120)
        result = run("app", "build", executable_compiler=probe_compiler)
        match = re.search(r"VO4_PROBE_ALLOCATIONS=(\d+)", result.stderr)
        os_match = re.search(r"VO4_PROBE_OS_CALLS=(\d+)", result.stderr)
        if not match or int(match.group(1)) < 4 or not os_match or int(os_match.group(1)) < 5:
            raise RuntimeError(f"Allocation probe did not exercise native linking: {result.stderr}")
        probe_binary = executable.read_bytes()
        for failure in range(1, int(match.group(1)) + 1):
            run("app", "build", status=1, executable_compiler=probe_compiler,
                environment=dict(env, VO4_PROBE_FAIL_AT=str(failure)))
            if executable.read_bytes() != probe_binary:
                raise RuntimeError("Driver allocation failure replaced the previous executable")
        for failure in range(1, int(os_match.group(1)) + 1):
            run("app", "build", status=1, executable_compiler=probe_compiler,
                environment=dict(env, VO4_PROBE_OS_FAIL_AT=str(failure)))
            if executable.read_bytes() != probe_binary:
                raise RuntimeError("Driver I/O failure replaced the previous executable")
        write("lib/src/lib/main.vo4",
              'module lib; extern "C" int64 add(int64 v_a, int64 v_b); '
              'export "C" int64 value() { unsafe { return add(1, 2); } }')
        result = run("lib", "build", executable_compiler=probe_compiler)
        match = re.search(r"VO4_PROBE_ALLOCATIONS=(\d+)", result.stderr)
        os_match = re.search(r"VO4_PROBE_OS_CALLS=(\d+)", result.stderr)
        if not match or not os_match:
            raise RuntimeError(f"Library allocation probe did not report its counts: {result.stderr}")
        for variable, count in (("VO4_PROBE_FAIL_AT", int(match.group(1))),
                                ("VO4_PROBE_OS_FAIL_AT", int(os_match.group(1)))):
            for failure in range(1, count + 1):
                run("lib", "build", status=1, executable_compiler=probe_compiler,
                    environment=dict(env, **{variable: str(failure)}))
                if (native_library.read_bytes(), (native_bundle / "lib.h").read_bytes()) != retained:
                    raise RuntimeError("Library failure changed a previous bundle")
        result = run("lib", "build", status=1, executable_compiler=probe_compiler,
                     environment=dict(env, VO4_PROBE_RENAME_COLLISION="1"))
        match = re.search(r"VO4_PROBE_COLLISION=(\d+):(.+)", result.stderr)
        if not match or Path(match.group(2)).stat().st_ino != int(match.group(1)) or list(Path(match.group(2)).iterdir()):
            raise RuntimeError(f"Library publication replaced a collision: {result.stderr}")
        write("lib/src/lib/main.vo4",
              'module lib; extern "C" int64 add(int64 v_a, int64 v_b); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        source = root / "direct.vo4"
        source.write_text('import std.console { print }; extern "C" int64 add(int64 v_a, int64 v_b); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        direct = subprocess.run([str(probe_compiler), "--c-header", str(project / "lib" / "api.h"),
                                 "--native-lib", str(provider), str(source)],
                                cwd=root, env=env, capture_output=True, text=True, timeout=120)
        if direct.returncode or "VO4_PROBE_ALLOCATIONS=" not in direct.stderr:
            raise RuntimeError(f"Source-build allocation probe failed: {direct.stderr}")
        execute(source.with_suffix(""), "3\n")
        provider_bytes = provider.read_bytes()
        replacing_backend = root / "replacing-backend"
        replacing_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, pathlib, sys\n"
            "if '-c' not in sys.argv:\n"
            "    pathlib.Path(os.environ['VO4_TEST_PROVIDER']).write_bytes(b'replaced')\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n", encoding="utf-8")
        replacing_backend.chmod(0o755)
        try:
            run("app", "build", unsafe, environment=dict(env, VO4_CLANG=str(replacing_backend),
                                                  VO4_TEST_PROVIDER=str(provider)))
        finally:
            provider.write_bytes(provider_bytes)
        execute(executable, "3\n")
        native_binary = executable.read_bytes()
        write("lib/api.h", "#include <stdint.h>\ndouble add(int64_t, int64_t);\n")
        run("app", "build", unsafe, status=1, contains="C header")
        if executable.read_bytes() != native_binary:
            raise RuntimeError("Invalid native header replaced the previous executable")
        write("lib/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        provider.rename(project / "lib" / "saved.dylib")
        try:
            run("app", "build", status=1, contains="must name a file inside the package")
            if executable.read_bytes() != native_binary:
                raise RuntimeError("Missing native library replaced the previous executable")
        finally:
            (project / "lib" / "saved.dylib").rename(provider)
        provider.rename(root / "outside.dylib")
        (project / "lib" / "escape.dylib").symlink_to(root / "outside.dylib")
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h']\nlibraries = ['escape.dylib']\n")
        run("app", "build", status=1, contains="must name a file inside the package")
        if executable.read_bytes() != native_binary:
            raise RuntimeError("Escaped native library replaced the previous executable")
        if (root / "injected").exists():
            raise RuntimeError("Native package path was interpreted as a shell command")
        print("PASS macOS packages, standalone C libraries, native dependencies, and output safety")


if __name__ == "__main__":
    main()
