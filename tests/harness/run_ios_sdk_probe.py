#!/usr/bin/env python3
"""Probe TinyCC and Apple Clang against the iOS SDK."""

import argparse
import platform
from pathlib import Path
import struct
import subprocess
import tempfile


FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"


def build_version(path, expected_type=6):
    data = path.read_bytes()
    if len(data) < 32 or data[:4] != b"\xcf\xfa\xed\xfe":
        raise RuntimeError(f"{path}: expected a 64-bit little-endian Mach-O")
    cpu, filetype, count, size = struct.unpack_from("<I4xIII", data, 4)
    if filetype != expected_type or size > len(data) - 32:
        raise RuntimeError(f"{path}: invalid Mach-O image header")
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
    parser.add_argument("--compiler", type=Path, help="Vo4 compiler for the generated-C probe")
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

        source = root / "probe.c"
        source.write_text("int main(void) { return 0; }\n", encoding="utf-8")
        tcc_object = root / "tiny.o"
        target = subprocess.run([str(args.tcc), "-target", "arm64-apple-ios15.0",
                                 "-c", str(source), "-o", str(tcc_object)],
                                capture_output=True, text=True, timeout=120)
        if target.returncode == 0:
            raise RuntimeError("TinyCC accepted -target; update this probe to inspect its iOS output")
        if "invalid option" not in target.stderr:
            raise RuntimeError(f"Unexpected TinyCC target error: {target.stderr}")
        subprocess.run([str(args.tcc), "-std=c99", "-c", str(source), "-o", str(tcc_object)],
                       check=True, timeout=120)
        if tcc_object.read_bytes()[:4] != b"\x7fELF":
            raise RuntimeError("TinyCC object format changed; update the iOS object-linking probe")
        link = subprocess.run([str(args.clang), "-target", "arm64-apple-ios15.0",
                               "-isysroot", sdk, str(tcc_object), "-o", str(root / "linked")],
                              capture_output=True, text=True, timeout=120)
        if link.returncode == 0:
            raise RuntimeError("Apple's iOS linker unexpectedly accepted the TinyCC object")
        print("PASS TinyCC rejects iOS target selection; Apple linker rejects its ELF object")

        if args.compiler:
            generated, reference_image = root / "generated.c", root / "reference-app"
            subprocess.run([str(args.compiler.resolve()), "--emit-c",
                            str(FIXTURES / "struct_class_field.vo4"), str(generated)],
                           check=True, timeout=120)
            subprocess.run([str(args.clang), "-target", "arm64-apple-ios15.0", "-isysroot", sdk,
                            "-std=c99", str(generated), "-o", str(reference_image)],
                           check=True, timeout=120)
            if build_version(reference_image, 2) != (0x0100000C, 2):
                raise RuntimeError("Apple Clang did not produce an iOS ARM64 executable from Vo4 C")
            print("PASS Apple Clang compiles and links generated Vo4 C for iOS ARM64")
            tiny_include = args.tcc.resolve().parent.parent / "lib" / "tcc" / "include"
            if not tiny_include.is_dir():
                raise RuntimeError(f"TinyCC private include directory not found: {tiny_include}")
            flags = ["-nostdinc", "-I" + str(tiny_include), "-I" + str(Path(sdk) / "usr" / "include"),
                     "-D__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__=150000",
                     "-D__has_feature(x)=0", "-D__has_extension(x)=0",
                     "-D__has_attribute(x)=0", "-D__has_builtin(x)=0"]
            compile_ios = subprocess.run([str(args.tcc), *flags, "-std=c99", "-c", str(generated),
                                          "-o", str(root / "generated.o")],
                                         capture_output=True, text=True, timeout=120)
            if compile_ios.returncode:
                if "error:" not in compile_ios.stderr:
                    raise RuntimeError(f"Unexpected iOS header failure: {compile_ios.stderr}")
                print("iOS-only SDK headers: TinyCC rejected generated C")
                print(compile_ios.stderr.strip().splitlines()[-1])
            else:
                print("iOS-only SDK headers: TinyCC accepted generated C with experimental feature macros")

        if platform.machine().lower() in ("arm64", "aarch64"):
            stub_source, stub = root / "stub.c", root / "wrong.tbd"
            stub_source.write_text("extern int vo4_unsupported(void);\n"
                                   "int main(void) { return vo4_unsupported(); }\n", encoding="utf-8")
            stub.write_text("--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos ]\n"
                            "install-name: '/tmp/libvo4wrong.dylib'\nexports:\n"
                            "  - targets: [ x86_64-macos ]\n"
                            "    symbols: [ _vo4_unsupported ]\n...\n", encoding="utf-8")
            compatible = root / "compatible.tbd"
            compatible.write_text(stub.read_text(encoding="utf-8").replace("x86_64-macos", "arm64-ios"),
                                  encoding="utf-8")
            subprocess.run([str(args.clang), "-target", "arm64-apple-ios15.0", "-isysroot", sdk,
                            "-o", str(root / "compatible"), str(stub_source), str(compatible)],
                           check=True, timeout=120)
            rejected = subprocess.run([str(args.clang), "-target", "arm64-apple-ios15.0", "-isysroot", sdk,
                                       "-o", str(root / "incompatible"), str(stub_source), str(stub)],
                                      capture_output=True, text=True, timeout=120)
            if rejected.returncode == 0 or "vo4_unsupported" not in rejected.stderr:
                raise RuntimeError(f"Apple's iOS linker did not reject the incompatible stub: {rejected.stderr}")
            tiny_stub = subprocess.run([str(args.tcc), "-nostdlib", "-L" + str(Path(sdk) / "usr" / "lib"),
                                        "-o", str(root / "tiny-stub"), str(stub_source),
                                        str(stub), "-lSystem"], capture_output=True, text=True, timeout=120)
            if tiny_stub.returncode:
                print("TinyCC rejected an incompatible x86-64 macOS text stub")
            else:
                print("TinyCC accepted an incompatible x86-64 macOS text stub for ARM64")
        print("iOS execution, device signing, installation and deployment are not tested")


if __name__ == "__main__":
    main()
