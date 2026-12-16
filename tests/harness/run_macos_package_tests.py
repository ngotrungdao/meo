#!/usr/bin/env python3
"""Verify macOS application package builds and native dependencies."""

import argparse
import fcntl
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--reference-cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc, clang = args.compiler.resolve(), args.cc.resolve(), args.reference_cc.resolve()
    unsafe = "--allow-unsafe-macos-native-snapshots"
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
        app_source = "module app; import lib; void main() { print(lib.value()); }"
        lib_source = "module lib; public int64 value() { return 42; }"
        write("app/vo4.toml", app_manifest)
        write("app/src/app/main.vo4", app_source)
        write("lib/vo4.toml", lib_manifest)
        write("lib/src/lib/main.vo4", lib_source)
        executable = project / "app" / "build" / "app"
        run("app", "build", contains=str(executable))
        execute(executable, "42\n")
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
        run("lib", "build", status=1, contains="standalone library packages are not yet supported")
        write("app/src/app/main.vo4",
              "module app; class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }")
        run("app", "build", "--no-weak-sets", status=1, contains="weak sets are disabled")
        write("app/src/app/main.vo4", app_source)

        write("lib/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        write("lib/provider.c", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n")
        provider = project / "lib" / "provider.dylib"
        subprocess.run([str(clang), "-dynamiclib", "-o", str(provider), str(project / "lib" / "provider.c")],
                       check=True, capture_output=True, timeout=60)
        write("lib/vo4.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.vo4",
              'module lib; extern "C" int64 add(int64 v_a, int64 v_b); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        lockfile.unlink()
        previous_binary = executable.read_bytes()
        run("app", "build", status=1, contains=unsafe)
        if executable.read_bytes() != previous_binary:
            raise RuntimeError("Rejected native package build replaced the previous executable")
        run("app", "build", unsafe)
        execute(executable, "3\n")
        wrapper = root / "clang-probe"
        wrapper.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            f"original = {str(ROOT / 'compiler' / 'src' / 'driver' / 'cli' / 'main_macos.c')!r}\n"
            f"replacement = {str(ROOT / 'tests' / 'fixtures' / 'macos_driver_allocation_probe.c')!r}\n"
            f"package = {str(ROOT / 'compiler' / 'src' / 'driver' / 'host' / 'macos' / 'package_macos.c')!r}\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}, '-fsanitize=address', '-fno-omit-frame-pointer']"
            " + [replacement if arg == original else arg for arg in sys.argv[1:] if arg != package])\n",
            encoding="utf-8")
        wrapper.chmod(0o755)
        probe_compiler = root / "vo4c-allocation-probe"
        subprocess.run([sys.executable, str(ROOT / "scripts" / "build.py"), "--clang", str(wrapper),
                        "--output", str(probe_compiler)], check=True, capture_output=True, timeout=120)
        result = run("app", "build", unsafe, executable_compiler=probe_compiler)
        match = re.search(r"VO4_PROBE_ALLOCATIONS=(\d+)", result.stderr)
        os_match = re.search(r"VO4_PROBE_OS_CALLS=(\d+)", result.stderr)
        if not match or int(match.group(1)) < 4 or not os_match or int(os_match.group(1)) < 5:
            raise RuntimeError(f"Allocation probe did not exercise native linking: {result.stderr}")
        probe_binary = executable.read_bytes()
        for failure in range(1, int(match.group(1)) + 1):
            run("app", "build", unsafe, status=1, executable_compiler=probe_compiler,
                environment=dict(env, VO4_PROBE_FAIL_AT=str(failure)))
            if executable.read_bytes() != probe_binary:
                raise RuntimeError("Driver allocation failure replaced the previous executable")
        for failure in range(1, int(os_match.group(1)) + 1):
            run("app", "build", unsafe, status=1, executable_compiler=probe_compiler,
                environment=dict(env, VO4_PROBE_OS_FAIL_AT=str(failure)))
            if executable.read_bytes() != probe_binary:
                raise RuntimeError("Driver I/O failure replaced the previous executable")
        source = root / "direct.vo4"
        source.write_text('extern "C" int64 add(int64 v_a, int64 v_b); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        direct = subprocess.run([str(probe_compiler), unsafe, "--c-header", str(project / "lib" / "api.h"),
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
        print("PASS macOS application packages, locks, native dependencies, and output safety")


if __name__ == "__main__":
    main()
