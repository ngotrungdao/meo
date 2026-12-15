#!/usr/bin/env python3
"""Clone and build TinyCC for the current host."""

import argparse
import os
from pathlib import Path
import platform
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parent.parent
REPOSITORY = "https://github.com/TinyCC/tinycc.git"


def run(command, cwd):
    if isinstance(command, str):
        display = command
    else:
        command = [str(part) for part in command]
        display = subprocess.list2cmdline(command)
    print("+", display, flush=True)
    subprocess.run(command, cwd=cwd, check=True)


def windows_build(source, stage):
    win32 = source / "win32"
    command = ["cmd.exe", "/d", "/c", "build-tcc.bat"]
    if shutil.which("cl"):
        command += ["-c", "cl"]
    elif not shutil.which("gcc"):
        program_files = os.environ.get("ProgramFiles(x86)")
        vswhere = Path(program_files) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe" if program_files else None
        if not vswhere or not vswhere.is_file():
            raise RuntimeError("Install MSVC C++ build tools or MinGW GCC before building TinyCC")
        result = subprocess.run(
            [str(vswhere), "-latest", "-products", "*", "-requires",
             "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"],
            check=True, capture_output=True, text=True,
        )
        installation = result.stdout.strip()
        if not installation:
            raise RuntimeError("MSVC C++ build tools were not found")
        developer = Path(installation) / "Common7" / "Tools" / "VsDevCmd.bat"
        if not developer.is_file():
            raise RuntimeError(f"MSVC developer environment not found: {developer}")
        machine = platform.machine().lower()
        architecture = {"amd64": "x64", "x86_64": "x64", "arm64": "arm64",
                        "aarch64": "arm64", "x86": "x86", "i386": "x86", "i686": "x86"}.get(machine)
        if not architecture:
            raise RuntimeError(f"Unsupported Windows architecture: {machine}")
        command = (f'cmd.exe /d /c call "{developer}" -no_logo -arch={architecture}'
                   " && call build-tcc.bat -c cl")
    run(command, win32)
    for name in ("tcc.exe", "libtcc.dll"):
        shutil.copy2(win32 / name, stage / name)
    for name in ("include", "lib"):
        shutil.copytree(win32 / name, stage / name)
    shutil.copy2(source / "COPYING", stage / "COPYING")

    extract = stage / "startup"
    extract.mkdir()
    run([stage / "tcc.exe", "-ar", "x", stage / "lib" / "libtcc1.a"], extract)
    shutil.copy2(extract / "crt1.o", stage / "lib" / "crt1.o")
    shutil.rmtree(extract)
    return stage / "tcc.exe", []


def unix_build(source, stage, destination, system):
    make = "gmake" if system in ("FreeBSD", "OpenBSD", "NetBSD") else "make"
    if not shutil.which(make):
        raise RuntimeError(f"{make} is required to build TinyCC")
    run(["./configure", f"--prefix={destination}"], source)
    run([make, f"-j{min(os.cpu_count() or 1, 8)}"], source)
    install_root = stage / "install"
    run([make, "install", f"DESTDIR={install_root}"], source)
    installed = install_root / destination.relative_to(destination.anchor)
    shutil.copy2(source / "COPYING", installed / "COPYING")
    return installed / "bin" / "tcc", ["-B", str(installed / "lib" / "tcc")]


def check_compiler(compiler, flags, stage):
    source = stage / "smoke.c"
    executable = stage / ("smoke.exe" if os.name == "nt" else "smoke")
    source.write_text("#include <stdio.h>\nint main(void) { return puts(\"tinycc-ok\") < 0; }\n",
                      encoding="utf-8")
    run([compiler, *flags, source, "-o", executable], stage)
    result = subprocess.run([str(executable)], cwd=stage, check=True, capture_output=True, text=True)
    if result.stdout.strip() != "tinycc-ok":
        raise RuntimeError(f"TinyCC smoke test produced unexpected output: {result.stdout!r}")


def install_distribution(distribution, destination, replace_existing=True):
    backup = None
    if destination.exists() or destination.is_symlink():
        if not replace_existing:
            raise RuntimeError(f"Refusing to replace existing explicit destination: {destination}")
        if destination.is_symlink() or not destination.is_dir() or (destination / ".git").exists():
            raise RuntimeError(f"Refusing to replace non-directory, symlink, or Git repository: {destination}")
        backup = Path(tempfile.mkdtemp(prefix=".tiny-backup-", dir=destination.parent))
        backup.rmdir()
        destination.rename(backup)
    try:
        distribution.rename(destination)
    except OSError:
        if backup:
            backup.rename(destination)
        raise
    if backup:
        shutil.rmtree(backup)


def main(output=None):
    system = platform.system()
    if system not in ("Windows", "Linux", "Darwin", "FreeBSD", "OpenBSD", "NetBSD"):
        raise RuntimeError(f"Unsupported platform: {system}")
    if output is None:
        if system != "Windows":
            raise RuntimeError("Specify a new, separate --output directory on Unix-like systems")
        destination = ROOT / "tiny"
    else:
        output = Path(output).expanduser()
        if not output.name:
            raise RuntimeError("TinyCC output must name a new directory")
        destination = output.parent.resolve() / output.name
        if not destination.parent.is_dir():
            raise RuntimeError(f"TinyCC output parent does not exist: {destination.parent}")
        if destination.exists() or destination.is_symlink():
            raise RuntimeError(f"Refusing to replace existing explicit destination: {destination}")
    if system == "Darwin" and not re.fullmatch(r"/[A-Za-z0-9._/-]+", str(destination)):
        raise RuntimeError("macOS TinyCC build output must use a path without spaces or shell metacharacters")
    if not shutil.which("git"):
        raise RuntimeError("Git is required to clone TinyCC")
    checkout_parent = Path(tempfile.mkdtemp(prefix="vo4-tinycc-source-",
                                            dir="/tmp" if system == "Darwin" else None))
    source = checkout_parent / "tinycc"
    print(f"TinyCC checkout will be retained at: {source}", flush=True)
    run(["git", "clone", "--depth", "1", REPOSITORY, source], ROOT)

    stage = Path(tempfile.mkdtemp(prefix=".tiny-stage-", dir=destination.parent))
    try:
        if system == "Windows":
            distribution = stage / "distribution"
            distribution.mkdir()
            compiler, flags = windows_build(source, distribution)
        else:
            compiler, flags = unix_build(source, stage, destination, system)
            distribution = compiler.parent.parent
        check_compiler(compiler, flags, stage)
        install_distribution(distribution, destination, replace_existing=output is None)
    finally:
        shutil.rmtree(stage)
    print(f"TinyCC installed in {destination}")


if __name__ == "__main__":
    try:
        parser = argparse.ArgumentParser(description=__doc__)
        parser.add_argument("--output", type=Path, help="New directory for a separate TinyCC installation")
        args = parser.parse_args()
        main(args.output)
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"TinyCC build failed: {error}", file=sys.stderr)
        sys.exit(1)
