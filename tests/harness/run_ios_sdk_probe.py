#!/usr/bin/env python3
"""Compare an iOS SDK reference image with a native macOS TinyCC image."""

import argparse
from pathlib import Path
import struct
import subprocess
import tempfile


FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"


def build_version(path):
    data = path.read_bytes()
    if len(data) < 32 or data[:4] != b"\xcf\xfa\xed\xfe":
        raise RuntimeError(f"{path}: expected a 64-bit little-endian Mach-O")
    cpu, filetype, count, size = struct.unpack_from("<I4xIII", data, 4)
    if filetype != 6 or size > len(data) - 32:
        raise RuntimeError(f"{path}: invalid Mach-O shared library header")
    end = 32 + size
    offset = 32
    platform = None
    for _ in range(count):
        if offset + 8 > end:
            raise RuntimeError(f"{path}: truncated Mach-O load command")
        command, length = struct.unpack_from("<II", data, offset)
        if length < 8 or length > end - offset:
            raise RuntimeError(f"{path}: invalid Mach-O load command")
        if command == 0x32:
            if length < 24 or platform is not None:
                raise RuntimeError(f"{path}: invalid Mach-O build version")
            platform = struct.unpack_from("<I", data, offset + 8)[0]
        offset += length
    if offset != end or platform is None:
        raise RuntimeError(f"{path}: missing or malformed Mach-O build version")
    return cpu, platform


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tcc", type=Path, required=True)
    parser.add_argument("--clang", type=Path, default=Path("/usr/bin/clang"))
    args = parser.parse_args()
    sdk = subprocess.run(["xcrun", "--sdk", "iphoneos", "--show-sdk-path"],
                         capture_output=True, text=True, check=True).stdout.strip()
    if not sdk or not Path(sdk).is_dir():
        raise RuntimeError("iOS SDK path is unavailable")
    with tempfile.TemporaryDirectory(prefix="vo4-ios-probe-", dir="/tmp") as directory:
        root = Path(directory)
        reference, native = root / "ios.dylib", root / "macos.dylib"
        subprocess.run([str(args.clang), "-target", "arm64-apple-ios15.0", "-isysroot", sdk,
                        "-dynamiclib", "-o", str(reference), str(FIXTURES / "apple_ffi_smoke.c")],
                       check=True)
        subprocess.run([str(args.tcc), "-std=c99", "-shared", "-o", str(native),
                        str(FIXTURES / "apple_ffi_smoke.c")], check=True)
        reference_cpu, reference_platform = build_version(reference)
        native_cpu, native_platform = build_version(native)
        if reference_cpu != 0x0100000C or reference_platform != 2:
            raise RuntimeError("Apple Clang did not produce an iOS ARM64 shared library")
        if native_platform != 1:
            raise RuntimeError(f"native TinyCC produced unexpected platform {native_platform}")
        print(f"PASS iOS SDK reference: ARM64 platform {reference_platform}; "
              f"native TinyCC: CPU {native_cpu:#x}, macOS platform {native_platform}")
        print("iOS linking, signing, deployment and execution are not tested")


if __name__ == "__main__":
    main()
