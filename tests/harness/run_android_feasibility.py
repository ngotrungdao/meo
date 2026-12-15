#!/usr/bin/env python3
"""Probe NDK output and a shell executable on an Android x86-64 emulator."""

import argparse
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import uuid


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--ndk", type=Path, required=True)
    parser.add_argument("--adb", type=Path)
    parser.add_argument("--serial")
    parser.add_argument("--compile-only", action="store_true")
    args = parser.parse_args()
    if not args.compile_only and (not args.adb or not args.serial):
        parser.error("--adb and --serial are required unless --compile-only is used")
    compiler, ndk = args.compiler.resolve(), args.ndk.resolve()
    toolchain = ndk / "toolchains" / "llvm" / "prebuilt" / "linux-x86_64" / "bin"
    clang, readelf, ar = toolchain / "clang", toolchain / "llvm-readelf", toolchain / "llvm-ar"

    def run(*command, env=None):
        result = subprocess.run([str(x) for x in command], capture_output=True, text=True,
                                timeout=120, env=env)
        if result.returncode:
            raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
        return result.stdout.strip()

    remote = "/data/local/tmp/vo4-feasibility-" + uuid.uuid4().hex
    with tempfile.TemporaryDirectory(prefix="vo4-android-feasibility-") as directory:
        root = Path(directory)
        source, header, provider = root / "main.vo4", root / "api.h", root / "provider.c"
        source.write_text('extern "C" int64 add(int64 v_a, int64 v_b); '
                          'void main() { unsafe { print(add(19, 23)); } }\n', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")
        provider.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n",
                            encoding="utf-8")
        generated = root / "program.c"
        run(compiler, "--emit-c", "--c-header", header, source, generated,
            env=dict(os.environ, VO4_TCC="/usr/bin/gcc"))
        for arch, machine in (("x86_64", 62), ("aarch64", 183)):
            output = root / arch
            output.mkdir()
            library, executable = output / "libvo4probe.so", output / "program"
            obj, archive, static_executable = output / "provider.o", output / "provider.a", output / "static"
            target = f"--target={arch}-linux-android35"
            run(clang, target, "-c", provider, "-o", obj)
            run(ar, "rcs", archive, obj)
            run(clang, target, "-shared", "-fPIC", "-Wl,-soname,libvo4probe.so",
                provider, "-o", library)
            run(clang, target, "-std=c99", generated, "-L", output, "-lvo4probe",
                "-lm", "-o", executable)
            run(clang, target, "-std=c99", generated, archive, "-lm", "-o", static_executable)
            for path in (obj, library, executable, static_executable):
                image = path.read_bytes()
                if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
                    raise RuntimeError(f"Incorrect Android ELF architecture: {path}")
            program_headers = run(readelf, "-l", executable)
            dependencies = run(readelf, "-d", executable)
            if "/system/bin/linker64" not in program_headers or "libvo4probe.so" not in dependencies:
                raise RuntimeError(f"Unexpected Android interpreter or dependencies for {arch}")
            print(f"PASS Android NDK API 35 {arch} generated C, static and shared links", flush=True)

        for name, fixture in (
            ("filesystem", ROOT / "examples" / "85_filesystem_write_text" / "demo" / "main.vo4"),
            ("process", ROOT / "examples" / "89_process_streams" / "app" / "main.vo4"),
        ):
            generated = root / (name + ".c")
            run(compiler, "--emit-c", fixture, generated)
            run(clang, "--target=x86_64-linux-android35", "-std=c99", generated, "-lm",
                "-o", root / "x86_64" / name)

        if args.compile_only:
            return
        device = [args.adb.resolve(), "-s", args.serial]
        if run(*device, "shell", "getprop", "ro.product.cpu.abi") != "x86_64":
            raise RuntimeError("The Android feasibility probe requires an x86_64 emulator")
        run(*device, "shell", "mkdir", remote)
        try:
            run(*device, "push", root / "x86_64" / "program", remote + "/program")
            run(*device, "push", root / "x86_64" / "static", remote + "/static")
            run(*device, "push", root / "x86_64" / "libvo4probe.so", remote + "/libvo4probe.so")
            for name in ("filesystem", "process"):
                run(*device, "push", root / "x86_64" / name, remote + "/" + name)
            command = (f"LD_LIBRARY_PATH={shlex.quote(remote)} "
                       f"{shlex.quote(remote + '/program')}")
            if run(*device, "shell", command) != "42":
                raise RuntimeError("Android emulator produced unexpected Vo4 program output")
            if run(*device, "shell", remote + "/static") != "42":
                raise RuntimeError("Android emulator static provider produced unexpected output")
            print("PASS Android x86_64 emulator shell executable and shared provider", flush=True)
            if run(*device, "shell", f"cd {shlex.quote(remote)} && ./filesystem") != "Hello, Vo4!":
                raise RuntimeError("Android emulator filesystem read/write produced unexpected output")
            print("PASS Android x86_64 emulator filesystem read/write", flush=True)
            process = subprocess.run([str(x) for x in [*device, "shell", remote + "/process",
                                                      "/system/bin/true"]],
                                     capture_output=True, text=True, timeout=120)
            output = (process.stdout + process.stderr).strip()
            if process.returncode == 0 and output == "exit: 0":
                print("OBSERVED Android child-process launch succeeded", flush=True)
            elif process.returncode == 1 and output == "process error: platform:38":
                print("OBSERVED Android child-process launch reports platform ENOSYS", flush=True)
            else:
                raise RuntimeError(f"Unexpected Android process result: {process.returncode}\n{output}")
        finally:
            run(*device, "shell", "rm", "-f", remote + "/program", remote + "/static",
                remote + "/libvo4probe.so", remote + "/filesystem", remote + "/process",
                remote + "/vo4-write-text-example.txt")
            run(*device, "shell", "rmdir", remote)


if __name__ == "__main__":
    main()
