#!/usr/bin/env python3
"""Build the Vo4 compiler with the Windows TinyCC distribution."""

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
        "driver_sources.c", "driver_backend.c", "native_headers.c", "native_libraries.c",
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


if __name__ == "__main__":
    try:
        build()
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"Vo4 build failed: {error}", file=sys.stderr)
        sys.exit(1)
