#!/usr/bin/env python3
"""Negative controls for leak detection and failed-build output preservation."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[1]


import argparse
import subprocess
import sys
import tempfile


ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=ROOT / "dist" / "meo.exe")
    parser.add_argument("--cc", type=Path, default=ROOT / "dist/llvm/bin/clang.exe")
    parser.add_argument("--sysroot", type=Path, default=ROOT / "dist/mingw")
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    compiler_command = [str(cc)]
    if sys.platform == "win32":
        compiler_command += [
            "--target=x86_64-w64-windows-gnu", f"--sysroot={args.sysroot.resolve()}",
            f"--ld-path={cc.parent / 'ld.lld.exe'}", "-rtlib=libgcc", "--unwindlib=libgcc",
            "-static",
        ]
    with tempfile.TemporaryDirectory(prefix="meo-negative-controls-") as folder:
        root = Path(folder)
        probe = root / ("allocation.exe" if sys.platform == "win32" else "allocation")
        build = subprocess.run([*compiler_command, "-DALLOCATION_PROBE_SELF_TEST", "-o", str(probe),
                                str(ROOT / "tests/memory/allocations/providers/allocation_probe.c")],
                               cwd=root, capture_output=True, text=True)
        if build.returncode:
            raise RuntimeError(build.stdout + build.stderr)
        normal = subprocess.run([str(probe)], cwd=root, capture_output=True, text=True)
        leak = subprocess.run([str(probe), "leak"], cwd=root, capture_output=True, text=True)
        combined = leak.stdout + leak.stderr
        if (normal.returncode or normal.stdout or normal.stderr or leak.returncode != 98 or
                "live allocation at exit: 7 bytes" not in combined or
                "1 blocks, 7 bytes live" not in combined):
            raise RuntimeError(f"allocation negative control failed: {normal.returncode} {combined}")
        print("PASS allocation accounting detects the intentional live allocation")

        source, output = root / "bad.meo", root / "preserved.c"
        source.write_text("void main() { missing(); }", encoding="utf-8")
        output.write_bytes(b"preserve-existing-output")
        result = subprocess.run([str(compiler), "--emit-c", str(source), str(output)],
                                cwd=root, capture_output=True, text=True)
        if (result.returncode == 0 or output.read_bytes() != b"preserve-existing-output" or
                "unknown callable function 'missing'" not in result.stderr):
            raise RuntimeError(f"failed-build output control failed: {result.returncode}\n"
                               f"{result.stdout}{result.stderr}")
        print("PASS failed build preserves prior output and reports its first error")
    return 0


if __name__ == "__main__":
    sys.exit(main())
