#!/usr/bin/env python3
"""Build the Vo4 compiler with TinyCC."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

from compiler_sources import ROOT, sources


def build():
    if os.name != "nt":
        raise RuntimeError("The Vo4 compiler build currently supports Windows only")
    tiny = ROOT / "tiny"
    destination = ROOT / "dist"
    backend = destination / "tcc"
    backend.mkdir(parents=True, exist_ok=True)
    for name in ("tcc.exe", "libtcc.dll", "include", "lib", "COPYING"):
        source = tiny / name
        if source.is_dir():
            shutil.copytree(source, backend / name, dirs_exist_ok=True)
        else:
            shutil.copy2(source, backend / name)

    with tempfile.TemporaryDirectory(prefix="vo4-runtime-") as directory:
        subprocess.run([str(tiny / "tcc.exe"), "-ar", "x", str(tiny / "lib" / "libtcc1.a")],
                       cwd=directory, check=True)
        shutil.copy2(Path(directory) / "crt1.o", backend / "lib" / "crt1.o")

    compiler = ROOT / "compiler" / "src"
    frontend = [compiler / "driver" / "main.c", compiler / "compiler.c"]
    frontend += sources("core") + sources("frontend") + sources("sema")
    drivers = [compiler / "driver" / name for name in (
        "driver_sources.c", "driver_backend.c", "native_headers.c", "native_symbols.c",
        "native_header_object.c", "native_libraries.c",
        "native_archive.c", "native_pe.c", "native_snapshots.c", "package_manifest.c",
        "package_build.c", "package_graph.c", "package_sources.c", "package_lock.c",
        "package_native.c", "package_paths.c",
    )]
    units = frontend + sources("codegen") + drivers + [ROOT / "third_party" / "tomlc17" / "tomlc17.c"]
    includes = [ROOT / "compiler" / "include", compiler, ROOT / "compiler" / "runtime",
                ROOT / "third_party" / "tomlc17"]
    command = [str(tiny / "tcc.exe"), "-std=c99", "-Wall", "-Wl,--dynamicbase",
               "-o", str(destination / "vo4c.exe")]
    for include in includes:
        command.extend(["-I", str(include)])
    command.extend(str(unit) for unit in units)
    command.append("-lshell32")
    subprocess.run(command, cwd=ROOT, check=True)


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
    units = [compiler / "driver" / "main_linux.c", compiler / "compiler.c"]
    units += [unit for group in ("core", "frontend", "sema", "codegen") for unit in sources(group)]
    units += [compiler / "driver" / name for name in (
        "native_symbols.c", "native_header_object.c", "native_linux_headers.c",
        "native_archive.c", "native_linux_shared.c", "native_linux_libraries.c",
        "native_linux_origin.c", "native_linux_link.c",
        "package_graph.c", "package_manifest.c", "package_lock.c", "package_native.c", "package_linux.c",
        "package_linux_paths.c", "package_linux_sources.c",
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


if __name__ == "__main__":
    try:
        if sys.platform.startswith("linux"):
            parser = argparse.ArgumentParser(description=__doc__)
            parser.add_argument("--tcc", type=Path, required=True, help="Path to a separate Linux TinyCC")
            parser.add_argument("--output", type=Path, required=True, help="Path for the Linux compiler")
            args = parser.parse_args()
            build_linux(args.tcc, args.output)
        else:
            if len(sys.argv) != 1:
                raise RuntimeError("The Windows build does not accept arguments")
            build()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Vo4 build failed: {error}", file=sys.stderr)
        sys.exit(1)
