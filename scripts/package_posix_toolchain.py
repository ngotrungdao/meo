#!/usr/bin/env python3
"""Stage a relocatable Clang/LLD toolchain beside a POSIX Meo installation."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[1]


def resolve_executable(value):
    path = Path(value) if value else None
    if path is None or not path.is_absolute():
        found = shutil.which(str(value or path or ""))
        if not found:
            raise RuntimeError(f"cannot find executable '{value}'")
        path = Path(found)
    path = path.resolve()
    if not path.is_file() or not os.access(path, os.X_OK):
        raise RuntimeError(f"not an executable file: {path}")
    return path


def copy_tree(source, destination):
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(source, destination, symlinks=True)


def write_wrapper(path, content):
    path.write_bytes(content.encode("utf-8"))
    path.chmod(0o755)


def collect_ldd_dependencies(binaries, destination):
    """Copy non-glibc runtime libraries so clang/LLD run without SDK packages."""
    seen = set()
    skipped = {"libc.so.6", "libm.so.6"}
    for binary in binaries:
        output = subprocess.run(["ldd", str(binary)], check=True,
                                capture_output=True, text=True).stdout
        for line in output.splitlines():
            parts = line.split("=>")
            if len(parts) != 2:
                continue
            library = parts[1].strip().split()[0]
            if not library.startswith("/"):
                continue
            source = Path(library).resolve()
            name = source.name
            if name in skipped or name.startswith("ld-linux"):
                continue
            if name in seen:
                continue
            seen.add(name)
            shutil.copy2(source, destination / name)


def collect_macos_dependencies(binaries, search_dirs, destination):
    """Copy non-system dylibs referenced by bundled Xcode tools."""
    queue = list(binaries)
    copied = set()
    while queue:
        binary = queue.pop()
        output = subprocess.run(["otool", "-L", str(binary)], check=True,
                                capture_output=True, text=True).stdout
        for line in output.splitlines()[1:]:
            dependency = line.strip().split(" (", 1)[0]
            if not dependency or dependency.startswith(("/usr/lib/", "/System/")):
                continue
            name = Path(dependency).name
            if name in copied:
                continue
            candidates = [Path(dependency)] if dependency.startswith("/") else []
            candidates.extend(directory / name for directory in search_dirs)
            source = next((candidate for candidate in candidates
                           if candidate.is_file()), None)
            if source is None:
                raise RuntimeError(
                    f"cannot resolve macOS tool dependency '{dependency}'")
            target = destination / name
            shutil.copy2(source, target)
            copied.add(name)
            queue.append(target)


def package_linux(install, clang_argument, lld_argument, gcc_argument):
    clang = resolve_executable(clang_argument or "clang")
    lld = resolve_executable(lld_argument or "ld.lld")
    gcc = resolve_executable(gcc_argument or "gcc")
    llvm_root = clang.parent.parent
    resource_dir = llvm_root / "lib" / "clang"
    if not resource_dir.is_dir():
        raise RuntimeError(f"Clang resource directory is missing: {resource_dir}")
    llvm = install / "llvm"
    if llvm.exists():
        shutil.rmtree(llvm)
    binary_dir = llvm / "bin"
    library_dir = llvm / "lib"
    binary_dir.mkdir(parents=True)
    library_dir.mkdir(parents=True)
    shutil.copy2(clang, binary_dir / "clang.real")
    shutil.copy2(lld, binary_dir / "ld.lld")
    copy_tree(resource_dir, library_dir / "clang")
    collect_ldd_dependencies((clang, lld), library_dir)
    write_wrapper(binary_dir / "clang", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
root=$(CDPATH= cd -- "$dir/.." && pwd)
export LD_LIBRARY_PATH="$root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$dir/clang.real" --sysroot="$root/sysroot" --gcc-toolchain="$root/sysroot/usr" \
  --ld-path="$dir/ld.lld" \
  -isystem "$root/sysroot/usr/include/x86_64-linux-gnu" \
  -isystem "$root/sysroot/usr/include" "$@"
""")
    sysroot = llvm / "sysroot"
    copy_tree(Path("/usr/include"), sysroot / "usr" / "include")
    copy_tree(Path("/usr/lib/gcc"), sysroot / "usr" / "lib" / "gcc")
    copy_tree(Path("/usr/lib/x86_64-linux-gnu"),
              sysroot / "usr" / "lib" / "x86_64-linux-gnu")
    loader = Path("/lib64/ld-linux-x86-64.so.2")
    if loader.exists():
        destination = sysroot / "lib64" / "ld-linux-x86-64.so.2"
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(loader.resolve(), destination)
    # Keep the compiler's standalone build path available for future re-staging.
    (llvm / "TOOLCHAIN.txt").write_text(
        f"linux clang={clang}\nlld={lld}\ngcc={gcc}\n", encoding="utf-8")


def package_macos(install, clang_argument, sdk_argument):
    clang = resolve_executable(clang_argument or "clang")
    sdk = Path(sdk_argument) if sdk_argument else None
    if sdk is None:
        found = subprocess.run(["xcrun", "--show-sdk-path"], check=True,
                               capture_output=True, text=True).stdout.strip()
        sdk = Path(found)
    sdk = sdk.resolve()
    if not sdk.is_dir():
        raise RuntimeError(f"macOS SDK is missing: {sdk}")
    llvm_root = clang.parent.parent
    resource_dir = llvm_root / "lib" / "clang"
    if not resource_dir.is_dir():
        raise RuntimeError(f"Clang resource directory is missing: {resource_dir}")
    llvm = install / "llvm"
    if llvm.exists():
        shutil.rmtree(llvm)
    binary_dir = llvm / "bin"
    library_dir = llvm / "lib"
    binary_dir.mkdir(parents=True)
    library_dir.mkdir(parents=True)
    shutil.copy2(clang, binary_dir / "clang.real")
    copy_tree(resource_dir, library_dir / "clang")
    lto = llvm_root / "lib" / "libLTO.dylib"
    if lto.is_file():
        shutil.copy2(lto, library_dir / "libLTO.dylib")
    tools = []
    for tool in ("ld", "dsymutil", "lipo", "ar", "ranlib", "install_name_tool"):
        found = subprocess.run(["xcrun", "--find", tool],
                               capture_output=True, text=True)
        if found.returncode == 0:
            source = Path(found.stdout.strip())
            if source.is_file():
                target = binary_dir / tool
                shutil.copy2(source, target)
                tools.append(target)
    collect_macos_dependencies(
        tools, (llvm_root / "lib", Path("/Library/Developer/CommandLineTools/usr/lib")),
        library_dir)
    copy_tree(sdk, llvm / "sysroot" / "MacOSX.sdk")
    write_wrapper(binary_dir / "clang", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
root=$(CDPATH= cd -- "$dir/.." && pwd)
PATH="$dir:${PATH:-/usr/bin:/bin}"
export PATH
exec "$dir/clang.real" -isysroot "$root/sysroot/MacOSX.sdk" "$@"
""")
    (llvm / "TOOLCHAIN.txt").write_text(
        f"macos clang={clang}\nsdk={sdk}\n", encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("linux", "macos"), required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--clang")
    parser.add_argument("--lld")
    parser.add_argument("--gcc")
    parser.add_argument("--sdk")
    args = parser.parse_args()
    install = args.install.resolve()
    if not (install / "meo").is_file() or not (install / "stdlib").is_dir():
        raise RuntimeError(f"installation is incomplete: {install}")
    if args.platform == "linux":
        package_linux(install, args.clang, args.lld, args.gcc)
    else:
        if sys.platform != "darwin":
            print("warning: staging macOS toolchain metadata on a non-macOS host",
                  file=sys.stderr)
        package_macos(install, args.clang, args.sdk)
    print(f"PASS staged bundled {args.platform} Clang toolchain in {install}")


if __name__ == "__main__":
    main()
