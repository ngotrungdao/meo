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


def resolve_debugger_tool(value, explicit):
    if explicit:
        return resolve_executable(explicit)
    candidates = [value]
    candidates.extend(value + "-" + str(version) for version in range(25, 17, -1))
    for name in candidates:
        found = shutil.which(name)
        if found:
            return resolve_executable(found)
    raise RuntimeError(f"cannot find executable '{value}'")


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


def write_wrapper(path, content):
    path.write_bytes(content.encode("utf-8"))
    path.chmod(0o755)


def collect_ldd_dependencies(binaries, destination):
    """Copy the recursive non-glibc runtime closure for the selected tools."""
    seen = {}
    skipped = {"libc.so.6", "libm.so.6"}
    pending = list(binaries)
    while pending:
        binary = pending.pop()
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
            pending.append(source)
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


def macos_rpaths(binary):
    output = subprocess.run(["otool", "-l", str(binary)], check=True,
                            capture_output=True, text=True).stdout.splitlines()
    result = []
    for index, line in enumerate(output):
        if line.strip() != "cmd LC_RPATH":
            continue
        for value in output[index + 1:index + 5]:
            stripped = value.strip()
            if stripped.startswith("path "):
                value = stripped.split(" ", 2)[1]
                if value.startswith("@loader_path/"):
                    value = str(binary.parent / value.removeprefix("@loader_path/"))
                elif value.startswith("@executable_path/"):
                    value = str(binary.parent / value.removeprefix("@executable_path/"))
                if value.startswith("/"):
                    result.append(Path(value))
                break
    return result


def macos_dependency_source(dependency, binary, search_dirs):
    suffix = Path(dependency).name
    candidates = []
    if dependency.startswith("/"):
        parts = Path(dependency).parts
        framework = next((index for index, part in enumerate(parts)
                          if part.endswith(".framework")), None)
        if framework is not None:
            suffix = str(Path(*parts[framework:]))
        candidates.append(Path(dependency))
    elif dependency.startswith("@loader_path/"):
        suffix = dependency.removeprefix("@loader_path/")
        candidates.append(binary.parent / suffix)
    elif dependency.startswith("@executable_path/"):
        suffix = dependency.removeprefix("@executable_path/")
        candidates.append(binary.parent / suffix)
    elif dependency.startswith("@rpath/"):
        suffix = dependency.removeprefix("@rpath/")
        for directory in (*macos_rpaths(binary), *search_dirs):
            candidates.extend((directory / suffix, directory / Path(suffix).name))
    else:
        candidates.extend(directory / Path(dependency).name for directory in search_dirs)
    return next((candidate.resolve() for candidate in candidates if candidate.is_file()), None), suffix


def collect_macos_dependencies(binaries, search_dirs, destination, install_name_tool):
    """Copy and relocate only the non-system dylibs required by staged LLVM tools."""
    queue = [(item[0], item[1]) if isinstance(item, tuple) else (item, item)
             for item in binaries]
    copied = {}
    processed = set()
    llvm = destination.parent
    while queue:
        source_binary, staged_binary = queue.pop()
        staged_key = str(staged_binary)
        if staged_key in processed:
            continue
        processed.add(staged_key)
        output = subprocess.run(["otool", "-L", str(source_binary)], check=True,
                                capture_output=True, text=True).stdout
        rpath = "@loader_path/" + os.path.relpath(destination, staged_binary.parent)
        subprocess.run([install_name_tool, "-add_rpath", rpath, str(staged_binary)],
                       capture_output=True, check=False)
        for line in output.splitlines()[1:]:
            dependency = line.strip().split(" (", 1)[0]
            if not dependency or dependency.startswith(("/usr/lib/", "/System/")):
                continue
            source, relative = macos_dependency_source(dependency, source_binary, search_dirs)
            if source is None:
                raise RuntimeError(f"cannot resolve macOS tool dependency '{dependency}'")
            framework = next((part for part in Path(relative).parts if part.endswith(".framework")), None)
            if framework:
                framework_source = next((parent for parent in (source, *source.parents)
                                         if parent.name == framework), None)
                if framework_source is None:
                    raise RuntimeError("cannot resolve framework dependency " + dependency)
                framework_relative = Path(*Path(relative).parts[:Path(relative).parts.index(framework) + 1])
                target_root = destination / framework_relative
                source_key = str(framework_source)
                if str(framework_relative) not in copied:
                    if target_root.exists():
                        shutil.rmtree(target_root)
                    shutil.copytree(framework_source, target_root, symlinks=True)
                    copied[str(framework_relative)] = target_root
                    binary_target = target_root / Path(relative).relative_to(framework_relative)
                    queue.append((source, binary_target))
                target = copied[str(framework_relative)] / Path(relative).relative_to(framework_relative)
            else:
                relative_path = Path(relative).name
                target = destination / relative_path
                source_key = str(relative_path)
                if source_key not in copied:
                    if source.is_symlink():
                        target.symlink_to(os.readlink(source))
                    else:
                        shutil.copy2(source, target)
                copied[source_key] = target
                queue.append((source, target))
            staged_relative = target.relative_to(destination).as_posix()
            replacement = "@rpath/" + staged_relative
            subprocess.run([install_name_tool, "-change", dependency, replacement,
                            str(staged_binary)], check=True, capture_output=True, text=True)
            if target.is_file() and not target.is_symlink():
                target_rpath = "@loader_path/" + os.path.relpath(destination, target.parent)
                subprocess.run([install_name_tool, "-add_rpath", target_rpath, str(target)],
                               capture_output=True, check=False)
                if target.suffix == ".dylib" or ".framework/" in target.as_posix():
                    subprocess.run([install_name_tool, "-id", replacement, str(target)],
                                   capture_output=True, check=False)


def package_linux(install, clang_argument, lld_argument, gcc_argument,
                  lldb_dap_argument=None, lldb_server_argument=None):
    clang = resolve_executable(clang_argument or "clang")
    lld = resolve_executable(lld_argument or "ld.lld")
    gcc = resolve_executable(gcc_argument or "gcc")
    lldb_dap = resolve_debugger_tool("lldb-dap", lldb_dap_argument)
    lldb_server = resolve_debugger_tool("lldb-server", lldb_server_argument)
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
    shutil.copy2(lldb_dap, binary_dir / "lldb-dap.real")
    shutil.copy2(lldb_server, binary_dir / "lldb-server")
    copy_tree(resource_dir, library_dir / "clang")
    shared = collect_ldd_dependencies((clang, lld, lldb_dap, lldb_server), library_dir)
    copy_linux_notices(llvm, [clang, lld, lldb_dap, lldb_server, gcc, *shared])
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
    write_wrapper(binary_dir / "lldb-dap", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
root=$(CDPATH= cd -- "$dir/.." && pwd)
export LD_LIBRARY_PATH="$root/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export PATH="$dir${PATH:+:$PATH}"
export LLDB_DEBUGSERVER_PATH="$dir/lldb-server"
exec "$dir/lldb-dap.real" "$@"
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
        f"linux clang={clang}\nlld={lld}\nlldb-dap={lldb_dap}\nlldb-server={lldb_server}\ngcc={gcc}\n", encoding="utf-8")


def package_macos(install, clang_argument, lld_argument,
                  lldb_dap_argument, lldb_server_argument, lldb_root_argument):
    clang = resolve_executable(clang_argument or "clang")
    lld = resolve_executable(lld_argument or "ld64.lld")
    lldb_dap = resolve_debugger_tool("lldb-dap", lldb_dap_argument)
    lldb_server = resolve_debugger_tool("lldb-server", lldb_server_argument)
    lldb_root = Path(lldb_root_argument).resolve() if lldb_root_argument else lldb_dap.parent.parent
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
    shutil.copy2(lld, binary_dir / "ld64.lld")
    shutil.copy2(lldb_dap, binary_dir / "lldb-dap.real")
    shutil.copy2(lldb_server, binary_dir / "lldb-server")
    copy_tree(resource_dir, library_dir / "clang")
    tools = (binary_dir / "clang.real", binary_dir / "ld64.lld",
             binary_dir / "lldb-dap.real", binary_dir / "lldb-server")
    lldb_lib = lldb_root / "lib"
    support = lldb_lib / "lldb"
    if support.is_dir():
        copy_tree(support, library_dir / "lldb")
    install_name_tool = shutil.which("install_name_tool")
    if not install_name_tool:
        raise RuntimeError("Xcode Command Line Tools are required for Mach-O relocation")
    collect_macos_dependencies(tuple(zip((clang, lld, lldb_dap, lldb_server), tools)),
                               (llvm_root / "lib", lldb_lib,
                               Path(lldb_root_argument).resolve() if lldb_root_argument else lldb_root,
                               llvm_root, lldb_root), library_dir, install_name_tool)
    for root in (llvm_root, lldb_root):
        for notice in (root / "LICENSE.txt", root / "LICENSE.TXT", root / "LICENSE"):
            if notice.is_file():
                (llvm / "licenses").mkdir(exist_ok=True)
                shutil.copyfile(notice, llvm / "licenses" / (root.name + "-" + notice.name))
    # Relocation changes Mach-O load commands, so re-sign the copied LLVM
    # executables and libraries with an ad-hoc signature for local execution.
    codesign = shutil.which("codesign")
    if not codesign:
        raise RuntimeError("Xcode Command Line Tools are required for ad-hoc signing")
    for path in llvm.rglob("*"):
        if path.is_file() and not path.is_symlink():
            kind = subprocess.run(["file", "-b", str(path)], check=True,
                                  capture_output=True, text=True).stdout
            if path.suffix != ".a" and "Mach-O" in kind and "archive" not in kind:
                subprocess.run([codesign, "--force", "--sign", "-", str(path)],
                               check=True, capture_output=True, text=True)
    write_wrapper(binary_dir / "clang", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
PATH="$dir:${PATH:-/usr/bin:/bin}"
export PATH
sdk=$(/usr/bin/xcrun --sdk macosx --show-sdk-path) || exit $?
for arg do
  case "$arg" in
    -c|-S|-E|-M|-MM|-fsyntax-only) exec "$dir/clang.real" -isysroot "$sdk" "$@" ;;
  esac
done
exec "$dir/clang.real" -isysroot "$sdk" --ld-path="$dir/ld64.lld" "$@"
""")
    write_wrapper(binary_dir / "lldb-dap", """#!/bin/sh
case "$0" in */*) dir=${0%/*};; *) dir=.;; esac
root=$(CDPATH= cd -- "$dir/.." && pwd)
export DYLD_LIBRARY_PATH="$root/lib${DYLD_LIBRARY_PATH:+:$DYLD_LIBRARY_PATH}"
export DYLD_FALLBACK_LIBRARY_PATH="$root/lib${DYLD_FALLBACK_LIBRARY_PATH:+:$DYLD_FALLBACK_LIBRARY_PATH}"
export PATH="$dir${PATH:+:$PATH}"
exec "$dir/lldb-dap.real" "$@"
""")
    (llvm / "TOOLCHAIN.txt").write_text(
        f"macos clang={clang}\nlld={lld}\nlldb-dap={lldb_dap}\nlldb-server={lldb_server}\nmacOS SDK: Xcode Command Line Tools required; not redistributed\n",
        encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", choices=("linux", "macos"), required=True)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--clang")
    parser.add_argument("--lld")
    parser.add_argument("--gcc")
    parser.add_argument("--lldb-dap")
    parser.add_argument("--lldb-server")
    parser.add_argument("--lldb-root")
    args = parser.parse_args()
    install = args.install.resolve()
    if not (install / "meo").is_file() or not (install / "stdlib").is_dir():
        raise RuntimeError(f"installation is incomplete: {install}")
    if args.platform == "linux":
        package_linux(install, args.clang, args.lld, args.gcc,
                      args.lldb_dap, args.lldb_server)
    else:
        if sys.platform != "darwin":
            print("warning: staging macOS toolchain metadata on a non-macOS host",
                  file=sys.stderr)
        package_macos(install, args.clang, args.lld,
                      args.lldb_dap, args.lldb_server, args.lldb_root)
    print(f"PASS staged bundled {args.platform} Clang toolchain in {install}")


if __name__ == "__main__":
    main()
