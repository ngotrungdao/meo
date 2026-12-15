#!/usr/bin/env python3
"""Probe NDK output and shell executables on Android 64-bit emulators."""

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
    host = "windows-x86_64" if os.name == "nt" else "linux-x86_64"
    suffix = ".exe" if os.name == "nt" else ""
    toolchain = ndk / "toolchains" / "llvm" / "prebuilt" / host / "bin"
    clang, readelf, ar = (toolchain / (name + suffix) for name in ("clang", "llvm-readelf", "llvm-ar"))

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
        environment = dict(os.environ)
        if os.name != "nt":
            environment["VO4_TCC"] = "/usr/bin/gcc"
        run(compiler, "--emit-c", "--c-header", header, source, generated, env=environment)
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
            for arch in ("x86_64", "aarch64"):
                run(clang, f"--target={arch}-linux-android35", "-std=c99", generated, "-lm",
                    "-o", root / arch / name)

        if args.compile_only:
            return
        device = [args.adb.resolve(), "-s", args.serial]
        abi = run(*device, "shell", "getprop", "ro.product.cpu.abi")
        arch = {"x86_64": "x86_64", "arm64-v8a": "aarch64"}.get(abi)
        if arch is None:
            raise RuntimeError(f"Unsupported Android device ABI: {abi}")
        run(*device, "shell", "mkdir", remote)
        try:
            run(*device, "push", root / arch / "program", remote + "/program")
            run(*device, "push", root / arch / "static", remote + "/static")
            run(*device, "push", root / arch / "libvo4probe.so", remote + "/libvo4probe.so")
            for name in ("filesystem", "process"):
                run(*device, "push", root / arch / name, remote + "/" + name)
            run(*device, "shell", "chmod", "755", remote + "/program", remote + "/static",
                remote + "/filesystem", remote + "/process")
            command = (f"LD_LIBRARY_PATH={shlex.quote(remote)} "
                       f"{shlex.quote(remote + '/program')}")
            if run(*device, "shell", command) != "42":
                raise RuntimeError("Android emulator produced unexpected Vo4 program output")
            if run(*device, "shell", remote + "/static") != "42":
                raise RuntimeError("Android emulator static provider produced unexpected output")
            print(f"PASS Android {abi} shell executable and shared provider", flush=True)
            if run(*device, "shell", f"cd {shlex.quote(remote)} && ./filesystem") != "Hello, Vo4!":
                raise RuntimeError("Android emulator filesystem read/write produced unexpected output")
            print(f"PASS Android {abi} filesystem read/write", flush=True)
            process = subprocess.run([str(x) for x in [*device, "shell", remote + "/process",
                                                      "/system/bin/true"]],
                                     capture_output=True, text=True, timeout=120)
            output = (process.stdout + process.stderr).strip()
            if process.returncode == 1 and output == "process error: platform:38":
                print(f"OBSERVED Android {abi} child launch reports platform ENOSYS", flush=True)
                return
            if process.returncode != 0 or output != "exit: 0":
                raise RuntimeError(f"Unexpected Android process result: {process.returncode}\n{output}")
            missing = subprocess.run([str(x) for x in [*device, "shell", remote + "/process",
                                                      "/does-not-exist"]],
                                     capture_output=True, text=True, timeout=120)
            if missing.returncode != 1 or missing.stdout.strip() != "process error: start:2":
                raise RuntimeError(f"Unexpected missing-child result: {missing.returncode}\n"
                                   f"{missing.stdout}{missing.stderr}")
            child_script = "if [ -e /proc/self/fd/9 ]; then printf leaked; else printf closed; fi"
            command = (f"exec 9>/dev/null; exec {shlex.quote(remote + '/process')} "
                       f"/system/bin/sh -c {shlex.quote(child_script)}")
            output = run(*device, "shell", command).splitlines()
            expected = [f"stdout byte: {value}" for value in b"closed"] + ["exit: 0"]
            if sorted(output) != sorted(expected):
                raise RuntimeError(f"Android child inherited an unrelated descriptor: {output}")
            print(f"PASS Android {abi} child launch, failure, and descriptor isolation", flush=True)
        finally:
            run(*device, "shell", "rm", "-f", remote + "/program", remote + "/static",
                remote + "/libvo4probe.so", remote + "/filesystem", remote + "/process",
                remote + "/vo4-write-text-example.txt")
            run(*device, "shell", "rmdir", remote)


if __name__ == "__main__":
    main()
