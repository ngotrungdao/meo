#!/usr/bin/env python3
"""Verify a POSIX Meo installation builds and runs without a system Clang."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    if os.name != "posix":
        print("bundled POSIX toolchain check requires Linux or macOS", file=sys.stderr)
        return 2
    work = Path(tempfile.mkdtemp(prefix="meo-bundled-toolchain-"))
    empty_path = work / "empty-path"
    empty_path.mkdir()
    environment = dict(os.environ)
    environment.pop("MEO_CLANG", None)
    environment["PATH"] = str(empty_path)
    try:
        created = subprocess.run(
            [str(compiler), "create", "cli", "bundled_app"], cwd=work,
            env=environment, capture_output=True, text=True, timeout=60)
        if created.returncode:
            raise RuntimeError("create failed: " + created.stdout + created.stderr)
        project = work / "bundled_app"
        built = subprocess.run(
            [str(compiler), "run"], cwd=project, env=environment,
            capture_output=True, text=True, timeout=120)
        if built.returncode or built.stdout != "Hello, world!\n":
            raise RuntimeError(
                f"bundled project run failed: exit {built.returncode}\n"
                + built.stdout + built.stderr)
        print("PASS bundled Clang builds and runs a project without PATH Clang")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
