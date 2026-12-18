#!/usr/bin/env python3
"""Reproduce the appended-byte impostor and check the provenance disclaimer."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


REVISION = "4218f7d4e18f711a4690970a803991694fd26f67"
LANE = Path(__file__).with_name("abi_cross_generation_tests.py")
ACK = "--acknowledge-unverified-provenance"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--repo", type=Path, default=LANE.resolve().parents[2])
    parser.add_argument("--sysroot", type=Path)
    args = parser.parse_args()

    help_result = subprocess.run([sys.executable, "-B", str(LANE), "--help"],
                                 check=True, capture_output=True, text=True, timeout=30)
    if "unverified" not in help_result.stdout.lower() or ACK not in help_result.stdout:
        raise RuntimeError("CLI help does not disclose the acknowledgement and limitation")

    with tempfile.TemporaryDirectory(prefix="vo4-abi-impostor-") as directory:
        impostor = Path(directory) / args.compiler.name
        shutil.copy2(args.compiler, impostor)
        if os.name == "nt":
            # Windows locates its toolchain alongside the executable.
            for name in ("llvm", "mingw"):
                shutil.copytree(args.compiler.resolve().parent / name, Path(directory) / name)
        with impostor.open("ab") as stream:
            stream.write(b"\0")
        command = [sys.executable, "-B", str(LANE), "--repo", str(args.repo.resolve()),
                   "--old-revision", REVISION, "--old-compiler", str(impostor),
                   "--current-compiler", str(args.compiler.resolve()),
                   "--cc", str(args.cc.resolve())]
        if args.sysroot:
            command.extend(["--sysroot", str(args.sysroot.resolve())])
        rejected = subprocess.run(command, capture_output=True, text=True, timeout=30)
        if rejected.returncode == 0 or ACK not in rejected.stderr:
            raise RuntimeError("Missing acknowledgement was not rejected:\n" +
                               rejected.stdout + rejected.stderr)
        identical = list(command)
        identical[identical.index("--old-compiler") + 1] = str(args.compiler.resolve())
        equal_result = subprocess.run(identical + [ACK], capture_output=True,
                                      text=True, timeout=30)
        if equal_result.returncode == 0 or "byte-identical" not in equal_result.stderr:
            raise RuntimeError("Identical compiler control failed:\n" +
                               equal_result.stdout + equal_result.stderr)
        accepted = subprocess.run(command + [ACK], capture_output=True, text=True, timeout=600)
        if accepted.returncode:
            raise RuntimeError("Impostor reproduction failed:\n" + accepted.stdout + accepted.stderr)
        output = accepted.stdout
        if ("UNVERIFIED PROVENANCE:" not in output or
                "source checks and hashes do not verify them" not in output or
                "not linked to compiler" not in output or
                "compiler origins remain UNVERIFIED" not in output or
                "linked to compiler revision" in output.lower() or
                "origins unverified" not in output.lower() or
                "old-compiler-library run" not in output or
                "current-library replacement run" not in output):
            raise RuntimeError("Impostor output failed provenance/upgrade assertions:\n" + output)
        print(output, end="")
        print("PASS: missing acknowledgement and identical compilers rejected; "
              "appended-byte impostor accepted "
              "only with explicitly unverified provenance")


if __name__ == "__main__":
    main()
