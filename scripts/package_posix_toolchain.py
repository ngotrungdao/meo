#!/usr/bin/env python3
"""Stage a relocatable Clang/LLD toolchain beside a POSIX Meo installation."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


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


ARTIFACT_UNSAFE = set(':"<>|*?\r\n')


def copy_tree(source, destination):
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(source, destination, symlinks=True)


def artifact_name_ok(name):
    return not any(character in ARTIFACT_UNSAFE for character in name)


LINUX_RUNTIME_PREFIXES = (
    "crt", "Scrt", "Mcrt", "gcrt", "rcrt",
    "libc.", "libc-", "libc_", "libm.", "libm-", "libmvec",
    "libdl.", "libpthread.", "libpthread_", "librt.", "libutil.",
    "libanl.", "libresolv.", "libgcc",
)


def copy_linux_entry(entry, target):
    if target.exists() or target.is_symlink():
        return
    if entry.is_symlink():
        target.symlink_to(os.readlink(entry))
    elif entry.is_file():
        shutil.copy2(entry, target)


def linux_linker_script_names(path):
    """Return library filenames named by a glibc linker script."""
    resolved = path.resolve() if path.is_symlink() else path
    if not resolved.is_file():
        return []
    data = resolved.read_bytes()
    if data.startswith(b"\x7fELF") or b"\0" in data[:128]:
        return []
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError:
        return []
    if "GROUP" not in text and "INPUT" not in text and "ld script" not in text:
        return []
    names = []
    for token in text.replace("(", " ").replace(")", " ").replace(",", " ").split():
        if token.startswith(("-", "/*", "*/", "*")) or token in {
            "GROUP", "INPUT", "AS_NEEDED", "OUTPUT_FORMAT", "SEARCH_DIR",
        }:
            continue
        name = Path(token).name
        if name and artifact_name_ok(name) and name not in {".", ".."}:
            names.append(name)
    return names


def copy_linux_runtime_libs(source, destination):
    """Copy the CRT, libc and libm files needed to link a Meo program."""
    destination.mkdir(parents=True, exist_ok=True)
    pending = []
    for entry in source.iterdir():
        if entry.is_dir() or not artifact_name_ok(entry.name):
            continue
        if (entry.name.startswith(LINUX_RUNTIME_PREFIXES)
                or entry.name == "ld-linux-x86-64.so.2"
                or entry.name.endswith("_nonshared.a")):
            copy_linux_entry(entry, destination / entry.name)
            pending.append(entry.name)
    seen = set()
    while pending:
        name = pending.pop()
        if name in seen:
            continue
        seen.add(name)
        copied = destination / name
        for referenced in linux_linker_script_names(copied):
            source_entry = source / referenced
            if not source_entry.exists() and not source_entry.is_symlink():
                continue
            copy_linux_entry(source_entry, destination / referenced)
            pending.append(referenced)


def copy_gcc_runtime(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for root, dirs, files in os.walk(source):
        dirs[:] = [name for name in dirs if artifact_name_ok(name)]
        relative = Path(root).relative_to(source)
        target_root = destination / relative
        target_root.mkdir(parents=True, exist_ok=True)
        for name in files:
            if not artifact_name_ok(name):
                continue
            if not (name.startswith(("crt", "libgcc")) or name.endswith(".h")):
                continue
            entry = Path(root) / name
            target = target_root / name
            if entry.is_symlink():
                target.symlink_to(os.readlink(entry))
            else:
                shutil.copy2(entry, target)


def copy_macos_sdk(source, destination):
    """Copy SDK headers, libraries and frameworks, omitting docs and illegal names."""
    if destination.exists():
        shutil.rmtree(destination)
    skip_dirs = {"share", "man", "doc", "docs"}
    for root, dirs, files in os.walk(source, followlinks=False):
        relative = Path(root).relative_to(source)
        dirs[:] = [name for name in dirs
                   if artifact_name_ok(name) and name not in skip_dirs]
        target_root = destination / relative
        target_root.mkdir(parents=True, exist_ok=True)
        # os.walk reports framework Headers and Versions/Current in dirs
        # even with followlinks disabled. Preserve local links without
        # traversing them or capturing paths into the developer's SDK.
        for name in dirs[:]:
            entry = Path(root) / name
            if entry.is_symlink():
                dirs.remove(name)
                link = os.readlink(entry)
                if not os.path.isabs(link) and entry.resolve().is_relative_to(source):
                    (target_root / name).symlink_to(link, target_is_directory=True)
        for name in files:
            if not artifact_name_ok(name):
                continue
            entry = Path(root) / name
            target = target_root / name
            if entry.is_symlink():
                target.symlink_to(os.readlink(entry))
            elif entry.is_file():
                shutil.copy2(entry, target)


def write_wrapper(path, content):
    path.write_bytes(content.encode("utf-8"))
    path.chmod(0o755)


def collect_ldd_dependencies(binaries, destination):
    """Copy non-glibc runtime libraries so clang/LLD run without SDK packages."""
    seen = {}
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
            # Preserve the requested SONAME. The resolved file can have a
            # more specific version than the name used by the ELF loader.
            name = parts[0].strip()
            if name in skipped or name.startswith("ld-linux"):
                continue
            if Path(name).name != name:
                raise RuntimeError("non-relocatable tool dependency " + name)
            if name in seen:
                if seen[name] != source:
                    raise RuntimeError("ambiguous tool dependency " + name)
                continue
            seen[name] = source
            shutil.copy2(source, destination / name)
    return list(seen.values())


def copy_linux_notices(llvm, tools):
    # Debian-family release builders provide installed notices for the
    # compiler, linker, development libraries and shared dependencies.
    if not shutil.which("dpkg-query"):
        return
    packages = {"libc6", "libc6-dev", "libgcc-s1", "linux-libc-dev"}
    for tool in tools:
        found = subprocess.run(["dpkg-query", "-S", str(tool)], text=True,
                               capture_output=True)
        for line in found.stdout.splitlines():
            package = line.split(":")[0]
            if package and Path(package).name == package:
                packages.add(package)
    notices = llvm / "licenses"
    notices.mkdir()
    for package in sorted(packages):
        source = Path("/usr/share/doc") / package / "copyright"
        if source.is_file():
            shutil.copyfile(source, notices / (package + ".txt"))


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
    shared = collect_ldd_dependencies((clang, lld), library_dir)
    copy_linux_notices(llvm, [clang, lld, gcc, *shared])
    write_wrapper(binary_dir / "clang", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
root=$(CDPATH= cd -- "$dir/.." && pwd)
export LD_LIBRARY_PATH="$root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
# Meo compiles C, links objects, or does both in one invocation. Clang
# diagnoses unused phase-specific options under strict header checks.
link=yes
headers=no
language=
expect_language=no
for arg do
  # A staged LLVM module can share the temporary unit.c filename.
  # Clang's explicit -x language takes precedence over that suffix.
  if [ "$expect_language" = yes ]; then
    language=$arg
    expect_language=no
    continue
  fi
  case "$arg" in
    -c|-S|-E|-M|-MM|-fsyntax-only) link=no ;;
    -x) expect_language=yes ;;
    -x?*) language=${arg#-x} ;;
    -*) ;;
    *)
      case "$language" in
        ir) ;;
        c|assembler-with-cpp) headers=yes ;;
        *) case "$arg" in *.c|*.h|*.S) headers=yes ;; esac ;;
      esac ;;
  esac
done
if [ "$link" = no ] && [ "$language" != ir ]; then headers=yes; fi
if [ "$headers" = yes ]; then
  set -- -isystem "$root/sysroot/usr/include/x86_64-linux-gnu" \
    -isystem "$root/sysroot/usr/include" "$@"
fi
if [ "$link" = yes ]; then
  set -- --ld-path="$dir/ld.lld" "$@"
fi
exec "$dir/clang.real" --sysroot="$root/sysroot" --gcc-toolchain="$root/sysroot/usr" "$@"
""")
    sysroot = llvm / "sysroot"
    # Host include trees may also contain unrelated third-party SDKs.
    for package in ("libc6-dev", "linux-libc-dev"):
        for line in subprocess.check_output(["dpkg-query", "-L", package], text=True).splitlines():
            source = Path(line)
            if line.startswith("/usr/include/") and source.is_file():
                destination = sysroot / line[1:]
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, destination)
    copy_gcc_runtime(Path("/usr/lib/gcc"), sysroot / "usr" / "lib" / "gcc")
    copy_linux_runtime_libs(Path("/usr/lib/x86_64-linux-gnu"),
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
    tools = [binary_dir / "clang.real"]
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
    copy_macos_sdk(sdk, llvm / "sysroot" / "MacOSX.sdk")
    for notice in (llvm_root / "LICENSE.txt", sdk / "SDKSettings.json"):
        if notice.is_file():
            (llvm / "licenses").mkdir(exist_ok=True)
            shutil.copyfile(notice, llvm / "licenses" / notice.name)
    write_wrapper(binary_dir / "clang", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
root=$(CDPATH= cd -- "$dir/.." && pwd)
PATH="$dir:${PATH:-/usr/bin:/bin}"
export PATH
exec "$dir/clang.real" -isysroot "$root/sysroot/MacOSX.sdk" "$@"
""")
    (llvm / "TOOLCHAIN.txt").write_text(
        f"macos clang={clang}\nsdk={sdk}\n", encoding="utf-8")


def configure_macos_author(install):
    """Opt-in, local Xcode installation for meo-bind's contained input review."""
    if sys.platform != "darwin" or os.uname().machine != "arm64":
        raise RuntimeError("requires macOS arm64")
    for item in ("release.json", "meo-bind", "stdlib/.meo-distribution.json"):
        if not (install / item).is_file():
            raise RuntimeError("expected an extracted Meo candidate")
    target = install / "llvm"
    if os.path.lexists(target):
        raise FileExistsError("refusing to replace " + str(target))
    def xcode(*args):
        return subprocess.check_output(["/usr/bin/xcrun", "--sdk", "macosx", *args],
                                       text=True).strip()
    with tempfile.TemporaryDirectory(dir=install, prefix=".author-") as folder:
        stage = Path(folder)
        package_macos(stage, xcode("--find", "clang"), xcode("--show-sdk-path"))
        subprocess.run([stage / "llvm/bin/clang", "--version"], check=True)
        if os.path.lexists(target):
            raise FileExistsError("refusing to replace " + str(target))
        (stage / "llvm").rename(target)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("linux", "macos"), required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--clang")
    parser.add_argument("--lld")
    parser.add_argument("--gcc")
    parser.add_argument("--sdk")
    parser.add_argument("--local-author", action="store_true",
                        help="configure a fresh Mac candidate with local Xcode for native review")
    args = parser.parse_args()
    install = args.install.resolve()
    if not (install / "meo").is_file() or not (install / "stdlib").is_dir():
        raise RuntimeError(f"installation is incomplete: {install}")
    if args.local_author:
        if args.platform != "macos" or any((args.clang, args.sdk, args.gcc, args.lld)):
            parser.error("--local-author uses the selected Xcode on macOS only")
        configure_macos_author(install)
    elif args.platform == "linux":
        package_linux(install, args.clang, args.lld, args.gcc)
    else:
        if sys.platform != "darwin":
            print("warning: staging macOS toolchain metadata on a non-macOS host",
                  file=sys.stderr)
        package_macos(install, args.clang, args.sdk)
    print(f"PASS staged bundled {args.platform} Clang toolchain in {install}")


if __name__ == "__main__":
    main()
