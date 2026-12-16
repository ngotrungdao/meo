#!/usr/bin/env python3
"""Build the Vo4 compiler."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from compiler_sources import ROOT, sources


def build(llvm_root, destination):
    if os.name != "nt":
        raise RuntimeError("The Vo4 compiler build currently supports Windows only")
    llvm_root = llvm_root.resolve()
    destination = destination.resolve()
    clang = llvm_root / "llvm" / "bin" / "clang.exe"
    linker = llvm_root / "llvm" / "bin" / "ld.lld.exe"
    sysroot = llvm_root / "mingw"
    if not clang.is_file() or not linker.is_file() or not (sysroot / "include").is_dir() or not (sysroot / "lib").is_dir():
        raise RuntimeError("LLVM root must contain llvm\\bin\\clang.exe, llvm\\bin\\ld.lld.exe, and a mingw sysroot")
    if llvm_root != destination and (llvm_root in destination.parents or destination in llvm_root.parents):
        raise RuntimeError("LLVM root and output directory must be separate or identical")
    environment = {key: value for key, value in os.environ.items()
                   if key.upper() in ("SYSTEMROOT", "TEMP", "TMP") and value}
    if not any(key.upper() == "SYSTEMROOT" for key in environment):
        raise RuntimeError("SystemRoot is required to run the Windows LLVM toolchain")
    tiny = ROOT / "tiny"
    compiler = ROOT / "compiler" / "src"
    frontend = [compiler / "driver" / "cli" / "main.c", compiler / "compiler.c"]
    frontend += sources("core") + sources("frontend") + sources("sema")
    drivers = [compiler.joinpath("driver", *parts) for parts in (
        ("host", "windows", "driver_sources.c"), ("host", "windows", "driver_backend.c"),
        ("host", "windows", "driver_compile.c"),
        ("host", "windows", "driver_windows_temp.c"),
        ("host", "windows", "clang_staging.c"), ("host", "windows", "clang_backend.c"),
        ("host", "windows", "clang_temp.c"),
        ("host", "windows", "native_headers.c"), ("toolchain", "tcc_windows.c"),
        ("toolchain", "clang_windows.c"),
        ("target", "windows_x64.c"),
        ("common", "native_symbols.c"), ("common", "source_build.c"),
        ("native", "elf64", "native_header_object.c"), ("host", "windows", "native_libraries.c"),
        ("native", "archive", "native_archive.c"), ("native", "elf64", "native_elf_object.c"),
        ("native", "pe-x64", "native_pe.c"),
        ("host", "windows", "native_snapshots.c"), ("common", "package_manifest.c"),
        ("host", "windows", "package_build.c"), ("common", "package_graph.c"),
        ("common", "package_compile.c"),
        ("host", "windows", "package_sources.c"), ("common", "package_lock.c"),
        ("host", "windows", "package_windows_lock.c"),
        ("common", "package_native.c"), ("host", "windows", "package_paths.c"),
    )]
    units = frontend + sources("codegen") + drivers + [ROOT / "third_party" / "tomlc17" / "tomlc17.c"]
    includes = [ROOT / "compiler" / "include", compiler, ROOT / "compiler" / "runtime",
                ROOT / "third_party" / "tomlc17"]
    destination.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="vo4-build-", dir=destination) as directory:
        built = Path(directory) / "vo4c.exe"
        command = [str(clang), "--no-default-config", "--target=x86_64-w64-windows-gnu",
                   f"--sysroot={sysroot}", f"--ld-path={linker}", "-rtlib=libgcc", "-static",
                   "-std=c99", "-Wall", "-Wl,--dynamicbase", "-o", str(built)]
        for include in includes:
            command.extend(["-I", str(include)])
        command.extend(str(unit) for unit in units)
        command.extend(["-lshell32", "-ladvapi32", "-lntdll"])
        subprocess.run(command, cwd=ROOT, env=environment, check=True)
        backend = destination / "tcc"
        backend.mkdir(parents=True, exist_ok=True)
        for name in ("tcc.exe", "libtcc.dll", "include", "lib", "COPYING"):
            source = tiny / name
            if source.is_dir():
                shutil.copytree(source, backend / name, dirs_exist_ok=True)
            else:
                shutil.copy2(source, backend / name)
        runtime = Path(directory) / "runtime"
        runtime.mkdir()
        subprocess.run([str(tiny / "tcc.exe"), "-ar", "x", str(tiny / "lib" / "libtcc1.a")],
                       cwd=runtime, check=True)
        shutil.copy2(runtime / "crt1.o", backend / "lib" / "crt1.o")
        shutil.copy2(runtime / "dllcrt1.o", backend / "lib" / "dllcrt1.o")
        if llvm_root != destination:
            for name in ("llvm", "mingw"):
                shutil.copytree(llvm_root / name, destination / name, dirs_exist_ok=True)
            package_metadata = llvm_root / "MINGW-PACKAGES.txt"
            if package_metadata.is_file():
                shutil.copy2(package_metadata, destination / package_metadata.name)
        os.replace(built, destination / "vo4c.exe")


def build_linux(tcc, output):
    tcc = tcc.resolve()
    output = output.parent.resolve() / output.name
    if not tcc.is_file() or not os.access(tcc, os.X_OK):
        raise RuntimeError(f"Linux TinyCC is not executable: {tcc}")
    if output == tcc:
        raise RuntimeError("Linux compiler output cannot replace TinyCC")
    if any(output == directory or directory in output.parents
           for directory in (ROOT / "dist", ROOT / "tiny")):
        raise RuntimeError("Linux output must be outside the Windows dist and tiny directories")
    if not output.parent.is_dir():
        raise RuntimeError(f"Output directory does not exist: {output.parent}")
    compiler = ROOT / "compiler" / "src"
    units = [compiler / "driver" / "cli" / "main_linux.c", compiler / "compiler.c"]
    units += [unit for group in ("core", "frontend", "sema", "codegen") for unit in sources(group)]
    units += [compiler.joinpath("driver", *parts) for parts in (
        ("common", "native_symbols.c"), ("common", "source_build.c"),
        ("native", "elf64", "native_header_object.c"),
        ("host", "linux", "driver_linux_backend.c"), ("host", "linux", "driver_linux_sources.c"),
        ("host", "linux", "driver_linux_compile.c"),
        ("host", "linux", "driver_linux_temp.c"),
        ("host", "linux", "native_linux_headers.c"), ("host", "linux", "native_linux_validation.c"),
        ("toolchain", "tcc_linux.c"), ("target", "linux.c"),
        ("native", "archive", "native_archive.c"), ("native", "elf64", "native_elf_object.c"),
        ("native", "elf64", "native_linux_shared.c"), ("host", "linux", "native_linux_libraries.c"),
        ("native", "elf64", "native_linux_origin.c"), ("host", "linux", "native_linux_link.c"),
        ("common", "package_graph.c"), ("common", "package_compile.c"),
        ("common", "package_manifest.c"), ("common", "package_lock.c"),
        ("host", "linux", "package_linux_lock.c"),
        ("common", "package_native.c"), ("host", "linux", "package_linux.c"),
        ("host", "linux", "package_linux_paths.c"), ("host", "linux", "package_linux_sources.c"),
    )]
    units.append(ROOT / "third_party" / "tomlc17" / "tomlc17.c")
    includes = [ROOT / "compiler" / "include", compiler, ROOT / "compiler" / "runtime",
                ROOT / "third_party" / "tomlc17"]
    with tempfile.TemporaryDirectory(prefix=".vo4-build-", dir=output.parent) as directory:
        built = Path(directory) / "vo4c"
        command = [str(tcc), "-std=c99", "-Wall", "-o", str(built)]
        for include in includes:
            command.extend(["-I", str(include)])
        command.extend(str(unit) for unit in units)
        command.append("-lm")
        subprocess.run(command, cwd=ROOT, check=True)
        os.replace(built, output)


def build_macos(tcc, output):
    tcc = tcc.resolve()
    output = output.parent.resolve() / output.name
    if not tcc.is_file() or not os.access(tcc, os.X_OK):
        raise RuntimeError(f"macOS TinyCC is not executable: {tcc}")
    if output == tcc:
        raise RuntimeError("macOS compiler output cannot replace TinyCC")
    if any(output == directory or directory in output.parents
           for directory in (ROOT / "dist", ROOT / "tiny")):
        raise RuntimeError("macOS output must be outside the Windows dist and tiny directories")
    if not output.parent.is_dir():
        raise RuntimeError(f"Output directory does not exist: {output.parent}")
    compiler = ROOT / "compiler" / "src"
    units = [compiler / "driver" / "cli" / "main_macos.c", compiler / "compiler.c"]
    units += [unit for group in ("core", "frontend", "sema", "codegen") for unit in sources(group)]
    units += [compiler.joinpath("driver", *parts) for parts in (
        ("common", "source_build.c"), ("common", "native_symbols.c"),
        ("toolchain", "tcc_linux.c"), ("native", "elf64", "native_header_object.c"),
        ("native", "macho64", "native_macho_dylib.c"),
        ("host", "macos", "native_macos_libraries.c"), ("host", "macos", "native_macos_image.c"),
        ("host", "macos", "package_macos.c"),
        ("host", "linux", "native_linux_headers.c"), ("host", "linux", "driver_linux_sources.c"),
        ("host", "linux", "driver_linux_temp.c"),
        ("common", "package_graph.c"), ("common", "package_compile.c"),
        ("common", "package_manifest.c"), ("common", "package_lock.c"),
        ("common", "package_native.c"), ("host", "linux", "package_linux_lock.c"),
        ("host", "linux", "package_linux_paths.c"), ("host", "linux", "package_linux_sources.c"),
    )]
    units.append(ROOT / "third_party" / "tomlc17" / "tomlc17.c")
    includes = [ROOT / "compiler" / "include", compiler, ROOT / "compiler" / "runtime",
                ROOT / "third_party" / "tomlc17"]
    with tempfile.TemporaryDirectory(prefix="vo4-build-", dir="/tmp") as directory, \
            tempfile.TemporaryDirectory(prefix=".vo4-build-", dir=output.parent) as stage:
        built = Path(directory) / "vo4c"
        command = [str(tcc), "-std=c99", "-Wall", "-o", str(built)]
        for include in includes:
            command.extend(["-I", str(include)])
        command.extend(str(unit) for unit in units)
        command.extend(["-lm", "-liconv"])
        subprocess.run(command, cwd=ROOT, check=True)
        staged = Path(stage) / "vo4c"
        shutil.copy2(built, staged)
        os.replace(staged, output)


if __name__ == "__main__":
    try:
        if sys.platform.startswith("linux") or sys.platform == "darwin":
            parser = argparse.ArgumentParser(description=__doc__)
            parser.add_argument("--tcc", type=Path, required=True, help="Path to a separate TinyCC")
            parser.add_argument("--output", type=Path, required=True, help="Path for the compiler")
            args = parser.parse_args()
            if sys.platform == "darwin":
                build_macos(args.tcc, args.output)
            else:
                build_linux(args.tcc, args.output)
        else:
            parser = argparse.ArgumentParser(description=__doc__)
            parser.add_argument("--llvm-root", type=Path,
                                help="LLVM bundle root containing llvm and mingw (default: output directory)")
            parser.add_argument("--output-dir", type=Path, default=ROOT / "dist",
                                help="Windows compiler and toolchain output directory")
            args = parser.parse_args()
            build(args.llvm_root or args.output_dir, args.output_dir)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Vo4 build failed: {error}", file=sys.stderr)
        sys.exit(1)
