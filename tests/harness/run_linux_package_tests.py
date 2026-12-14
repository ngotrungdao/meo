#!/usr/bin/env python3
"""Verify Linux local package builds, lockfiles, paths, and cleanup."""

import argparse
import fcntl
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    env = dict(os.environ, VO4_TCC=str(tcc))
    with tempfile.TemporaryDirectory(prefix="vo4-linux-package-") as directory:
        root = Path(directory)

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
            leftovers = list((root / package / "build").glob(".vo4-c-*.c"))
            leftovers += list((root / package / "build").glob("*.vo4-??????"))
            leftovers += list((root / package).glob("vo4.lock.tmp-*"))
            if leftovers:
                raise RuntimeError(f"Package build left temporary files: {leftovers}")
            return result

        def output(path, expected):
            result = subprocess.run([str(path)], cwd=root, capture_output=True, text=True, timeout=30)
            if result.returncode or result.stdout != expected:
                raise RuntimeError(f"Unexpected package output: {result.stdout}{result.stderr}")

        app_manifest = manifest("app", "application", [("lib", "../lib")])
        lib_manifest = manifest("lib")
        app_source = "module app; import lib; void main() { print(lib.value()); }"
        write("app/vo4.toml", app_manifest)
        write("app/src/app/main.vo4", app_source)
        write("lib/vo4.toml", lib_manifest)
        write("lib/src/lib/main.vo4", "module lib; public int64 value() { return 42; }")
        exe = root / "app" / "build" / "app"
        run("app", "build", contains=str(exe))
        output(exe, "42\n")
        (root / "app" / "src" / "missing-link").symlink_to(root / "missing")
        (root / "app" / "src" / "app" / "directory.vo4").mkdir()
        (root / "app" / "src" / "app" / "missing.vo4").symlink_to(root / "missing")
        run("app", "build")
        output(exe, "42\n")
        original = exe.read_bytes()
        write("app/src/app/main.vo4", "module app; void main() { invalid; }")
        run("app", "build", status=1, contains="previous executable preserved")
        if exe.read_bytes() != original:
            raise RuntimeError("Failed package build replaced the executable")
        write("app/src/app/main.vo4", app_source)
        broken_env = dict(env, VO4_TCC=str(root / "missing-tcc"))
        run("app", "build", status=1, contains="could not start TinyCC", environment=broken_env)
        if exe.read_bytes() != original:
            raise RuntimeError("Backend failure replaced the executable")
        lock_path = root / "app" / "build" / ".vo4-build.lock"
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
        write("lib/src/app/collision.vo4", "module app;")
        run("app", "build", status=1, contains="module 'app' is visible")
        (root / "lib" / "src" / "app" / "collision.vo4").unlink()
        write("lib/vo4.toml", manifest("lib", deps=[("app", "../app")]))
        run("app", "build", status=1, contains="dependency cycle")
        write("lib/vo4.toml", lib_manifest)
        run("lib", "build", status=1, contains="standalone library")
        write("common/vo4.toml", manifest("common"))
        write("common/src/common/main.vo4", "module common; public int64 value() { return 42; }")
        write("lib/vo4.toml", manifest("lib", deps=[("common", "../common")]))
        write("lib/src/lib/main.vo4", "module lib; import common; public int64 value() { return common.value(); }")
        run("app", "build")
        output(exe, "42\n")
        write("app/src/app/main.vo4", "module app; import common; void main() { print(common.value()); }")
        run("app", "build", status=1, contains="could not resolve module 'common'")
        write("app/src/app/main.vo4", app_source)
        write("lib/vo4.toml", lib_manifest)
        write("lib/src/lib/main.vo4", "module lib; public int64 value() { return 42; }")
        write("app/src/app/main.vo4", "module app; class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }")
        run("app", "build", "--no-weak-sets", status=1, contains="weak sets are disabled")
        write("app/src/app/main.vo4", app_source)
        run("app", "build", "--locked", status=1, contains="vo4.lock is missing")
        run("app", "update", contains="updated vo4.lock")
        lockfile = root / "app" / "vo4.lock"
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
        write("empty/vo4.toml", manifest("empty"))
        (root / "empty" / "src").mkdir()
        write("lib/vo4.toml", manifest("lib", deps=[("empty", "../empty")]))
        run("app", "build", status=1, contains="vo4.lock is stale")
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
        run("app", "build", "--locked", status=1, contains="invalid vo4.lock")
        lockfile.unlink()
        write("lib/vo4.toml", lib_manifest)
        outside = root / "outside"
        outside.mkdir()
        (outside / "external.vo4").write_text("module escape; public int64 value() { return 1; }", encoding="utf-8")
        (root / "app" / "src" / "escape").symlink_to(outside, target_is_directory=True)
        write("app/src/app/main.vo4", "module app; import escape; void main() { print(escape.value()); }")
        run("app", "build", status=1, contains="escapes src")
        (root / "app" / "src" / "escape").unlink()
        write("app/src/app/main.vo4", app_source)
        write("app/vo4.toml", manifest("app", "application", extra="entry = '../lib/src/lib/main.vo4'\n"))
        run("app", "build", status=1, contains="entry must be")
        write("app/vo4.toml", manifest("app", "application", extra="entry = 'src/./alternate/start.vo4'\n"))
        write("app/src/alternate/start.vo4", "module alternate; void main() { print(7); }")
        run("app", "build")
        output(exe, "7\n")
        write("app/vo4.toml", manifest("app", "application", extra="[native]\nheaders = ['api.h']\n"))
        run("app", "build", status=1, contains="native interoperability is not supported")
        write("app/vo4.toml", manifest("app", "application"))
        write("app/src/app/main.vo4", 'module app; extern "C" int64 external_function(); void main() {}')
        run("app", "build", status=1, contains="native interoperability is not supported")
        unicode = "mèo"
        write("unicode/vo4.toml", manifest(unicode, "application"))
        write(f"unicode/src/{unicode}/main.vo4", f"module {unicode}; void main() {{ print(9); }}")
        run("unicode", "build")
        output(root / "unicode" / "build" / unicode, "9\n")
        print("PASS Linux package graphs, lockfiles, paths, and failure cleanup")


if __name__ == "__main__":
    main()
