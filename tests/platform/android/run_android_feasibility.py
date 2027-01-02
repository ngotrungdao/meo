#!/usr/bin/env python3
"""Probe NDK output and shell executables on Android 64-bit emulators."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import re
import shlex
import subprocess
import tempfile
import uuid


ROOT = TESTS.parent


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

    remote = "/data/local/tmp/meo-feasibility-" + uuid.uuid4().hex
    with tempfile.TemporaryDirectory(prefix="meo-android-feasibility-") as directory:
        root = Path(directory)
        source, header, provider = root / "main.meo", root / "api.h", root / "provider.c"
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(19, 23)); } }\n', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")
        provider.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n",
                            encoding="utf-8")
        generated = root / "program.c"
        environment = dict(os.environ, MEO_CLANG=str(clang))
        run(compiler, "--emit-c", "--c-header", header, source, generated, env=environment)
        for arch, machine in (("x86_64", 62), ("aarch64", 183)):
            output = root / arch
            output.mkdir()
            library, executable = output / "libmeoprobe.so", output / "program"
            obj, archive, static_executable = output / "provider.o", output / "provider.a", output / "static"
            target = f"--target={arch}-linux-android35"
            run(clang, target, "-c", provider, "-o", obj)
            run(ar, "rcs", archive, obj)
            run(clang, target, "-shared", "-fPIC", "-Wl,-soname,libmeoprobe.so",
                provider, "-o", library)
            run(clang, target, "-std=c99", generated, "-L", output, "-lmeoprobe",
                "-lm", "-o", executable)
            run(clang, target, "-std=c99", generated, archive, "-lm", "-o", static_executable)
            for path in (obj, library, executable, static_executable):
                image = path.read_bytes()
                if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
                    raise RuntimeError(f"Incorrect Android ELF architecture: {path}")
            program_headers = run(readelf, "-l", executable)
            dependencies = run(readelf, "-d", executable)
            if "/system/bin/linker64" not in program_headers or "libmeoprobe.so" not in dependencies:
                raise RuntimeError(f"Unexpected Android interpreter or dependencies for {arch}")
            print(f"PASS Android NDK API 35 {arch} generated C, static and shared links", flush=True)

        for name, fixture in (
            ("filesystem", ROOT / "examples" / "85_filesystem_write_text" / "demo" / "main.meo"),
            ("process", ROOT / "examples" / "89_process_streams" / "app" / "main.meo"),
        ):
            generated = root / (name + ".c")
            run(compiler, "--emit-c", fixture, generated)
            for arch in ("x86_64", "aarch64"):
                run(clang, f"--target={arch}-linux-android35", "-std=c99", generated, "-lm",
                    "-o", root / arch / name)

        app = root / "app"
        app.mkdir()
        source = app / "main.meo"
        source.write_text("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    try {
        own p.ChildProcess childOwner = new p.ChildProcess("/system/bin/true", argsView);
        childOwner.wait(p.StreamReady.Exit, -1);
        print(childOwner.exitCode());
    } catch (p.ProcessError errorValue) { print(errorValue.operationValue); print(errorValue.codeValue); }
}
""", encoding="utf-8")
        run(compiler, "--emit-c", source, root / "program.c")
        launcher = root / "high_fd.c"
        launcher.write_text("""\
#include <fcntl.h>
#include <sys/resource.h>
#include <unistd.h>
int main(int argc, char **argv) {
    if (argc < 2) return 1;
    int fd = open("/dev/null", O_RDONLY);
    if (fd < 0 || fcntl(fd, F_DUPFD, 128) < 0 || close(fd)) return 2;
    struct rlimit limit = {32, 32};
    if (setrlimit(RLIMIT_NOFILE, &limit)) return 3;
    execv(argv[1], argv + 1);
    return 4;
}
""", encoding="utf-8")
        for arch in ("x86_64", "aarch64"):
            target = f"--target={arch}-linux-android35"
            run(clang, target, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
                "-I", root, "-I", ROOT / "tests", "-o", root / arch / "process_probe",
                ROOT / "tests" / "platform/linux/providers/linux_process_probe.c", "-lm")
            run(clang, target, "-std=c99", launcher, "-o", root / arch / "high_fd")
        source.write_text("""\
module app; import std.console { print }; import std.process as p;
void main() {
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add("-c"); argsOwner.add("echo $$ > child.pid; printf x; exec sleep 30");
    own p.ChildProcess childOwner = new p.ChildProcess("/system/bin/sh", argsView);
    own NativeBuffer buffer = new NativeBuffer(1);
    weak NativeBuffer bufferView = buffer;
    childOwner.wait(p.StreamReady.Stdout, -1);
    childOwner.readStdout(bufferView, 0, 1);
    string messageValue = `value:${buffer[0]}`;
    print(messageValue);
}
""", encoding="utf-8")
        run(compiler, "--emit-c", source, root / "program.c")
        for arch in ("x86_64", "aarch64"):
            run(clang, f"--target={arch}-linux-android35", "-std=c99",
                "-DMEO_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
                "-I", root, "-I", ROOT / "tests", "-o", root / arch / "process_live_probe",
                ROOT / "tests" / "platform/linux/providers/linux_process_probe.c", "-lm")
        no_shebang = root / "no-shebang"
        no_shebang.write_text("echo should-not-run\n", encoding="ascii")

        run(compiler, "--emit-c", ROOT / "tests" / "language/classes/runtime/static_members.meo", root / "program.c")
        for arch in ("x86_64", "aarch64"):
            target = f"--target={arch}-linux-android35"
            for name, fixture, flags in (
                ("context_fatal", "runtime_context_probe.c", ("-DMEO_TEST_FATAL",)),
                ("context_parallel", "runtime_context_threads_probe.c", ()),
            ):
                run(clang, target, "-std=c99", "-DMEO_LIBRARY_RUNTIME", "-DMEO_RUNTIME_VALIDATE",
                    *flags, "-I", root, input_path(fixture),
                    "-o", root / arch / name, "-lm")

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
            run(*device, "push", root / arch / "libmeoprobe.so", remote + "/libmeoprobe.so")
            for name in ("filesystem", "process", "process_probe", "process_live_probe", "high_fd",
                         "context_fatal", "context_parallel"):
                run(*device, "push", root / arch / name, remote + "/" + name)
            run(*device, "push", no_shebang, remote + "/no-shebang")
            run(*device, "shell", "chmod", "755", remote + "/program", remote + "/static",
                remote + "/filesystem", remote + "/process", remote + "/process_probe",
                remote + "/process_live_probe", remote + "/high_fd", remote + "/no-shebang",
                remote + "/context_fatal", remote + "/context_parallel")
            command = (f"LD_LIBRARY_PATH={shlex.quote(remote)} "
                       f"{shlex.quote(remote + '/program')}")
            if run(*device, "shell", command) != "42":
                raise RuntimeError("Android emulator produced unexpected Meo program output")
            if run(*device, "shell", remote + "/static") != "42":
                raise RuntimeError("Android emulator static provider produced unexpected output")
            print(f"PASS Android {abi} shell executable and shared provider", flush=True)
            if run(*device, "shell", f"cd {shlex.quote(remote)} && ./filesystem") != "Hello, Meo!":
                raise RuntimeError("Android emulator filesystem read/write produced unexpected output")
            print(f"PASS Android {abi} filesystem read/write", flush=True)
            fatal = subprocess.run([str(x) for x in [*device, "shell", remote + "/context_fatal"]],
                                   capture_output=True, text=True, timeout=120)
            if fatal.returncode or "MEO object allocation failed" not in fatal.stdout + fatal.stderr:
                raise RuntimeError(f"Android fatal context cleanup failed: {fatal.returncode}\n"
                                   f"{fatal.stdout}{fatal.stderr}")
            if run(*device, "shell", remote + "/context_parallel"):
                raise RuntimeError("Android parallel context probe produced unexpected output")
            print(f"PASS Android {abi} fatal cleanup and parallel runtime contexts", flush=True)
            process = subprocess.run([str(x) for x in [*device, "shell", remote + "/process",
                                                      "/system/bin/true"]],
                                     capture_output=True, text=True, timeout=120)
            output = (process.stdout + process.stderr).strip()
            if process.returncode != 0 or output != "exit: 0":
                raise RuntimeError(f"Unexpected Android process result: {process.returncode}\n{output}")
            if run(*device, "shell", f"PATH=/system/bin {shlex.quote(remote + '/process')} true") != "exit: 0":
                raise RuntimeError("Android child PATH lookup failed")
            command = (f"{shlex.quote(remote + '/process')} /system/bin/sh -c "
                       f"{shlex.quote('exit 127')}")
            if run(*device, "shell", command) != "exit: 127":
                raise RuntimeError("Android child exit 127 was confused with a launch failure")
            missing = subprocess.run([str(x) for x in [*device, "shell", remote + "/process",
                                                      "/does-not-exist"]],
                                     capture_output=True, text=True, timeout=120)
            if missing.returncode != 1 or missing.stdout.strip() != "process error: start:2":
                raise RuntimeError(f"Unexpected missing-child result: {missing.returncode}\n"
                                   f"{missing.stdout}{missing.stderr}")
            bad_format = subprocess.run([str(x) for x in [*device, "shell", remote + "/process",
                                                         remote + "/no-shebang"]],
                                        capture_output=True, text=True, timeout=120)
            if bad_format.returncode != 1 or bad_format.stdout.strip() != "process error: start:8":
                raise RuntimeError(f"Unexpected non-executable-format result: {bad_format.returncode}\n"
                                   f"{bad_format.stdout}{bad_format.stderr}")
            child_script = "if [ -e /proc/self/fd/9 ]; then printf leaked; else printf closed; fi"
            command = (f"exec 9>/dev/null; exec {shlex.quote(remote + '/process')} "
                       f"/system/bin/sh -c {shlex.quote(child_script)}")
            output = run(*device, "shell", command).splitlines()
            expected = [f"stdout byte: {value}" for value in b"closed"] + ["exit: 0"]
            if sorted(output) != sorted(expected):
                raise RuntimeError(f"Android child inherited an unrelated descriptor: {output}")
            high_script = "if [ -e /proc/self/fd/128 ]; then printf leaked; else printf closed; fi"
            command = (f"{shlex.quote(remote + '/high_fd')} {shlex.quote(remote + '/process')} "
                       f"/system/bin/sh -c {shlex.quote(high_script)}")
            output = run(*device, "shell", command).splitlines()
            if sorted(output) != sorted(expected):
                raise RuntimeError(f"Android child inherited a high descriptor: {output}")
            probe = remote + "/process_probe"
            if run(*device, "shell", probe, "0") != "0":
                raise RuntimeError("Android child allocation probe failed")
            # These are Android errno values, which may differ from the host's.
            for fault, operation, code in (
                ("pipe1", "pipe", 24), ("pipe2", "pipe", 24),
                ("pipe3", "pipe", 24), ("report-pipe", "start", 24),
                ("fcntl", "pipe", 5), ("fork", "start", 11),
                ("close-range", "start", 38), ("dup2", "start", 5),
                ("report-read", "start", 5), ("close", "start", 5),
            ):
                command = f"MEO_PROCESS_FAULT={fault} {shlex.quote(probe)} 0"
                result = subprocess.run([str(x) for x in [*device, "shell", command]],
                                        capture_output=True, text=True, timeout=30)
                if result.returncode or result.stdout.strip() != f"{operation}\n{code}" or result.stderr:
                    raise RuntimeError(f"Android child cleanup probe failed: {fault}: "
                                       f"{result.returncode}\n{result.stdout}{result.stderr}")
            for failure in range(1, 128):
                result = subprocess.run([str(x) for x in [*device, "shell", probe, str(failure)]],
                                        capture_output=True, text=True, timeout=30)
                if result.returncode == 0 and result.stdout.strip() == "0" and not result.stderr:
                    if failure == 1:
                        raise RuntimeError("Android child allocation sweep exercised no failures")
                    break
                if (result.returncode != 1 or
                        not re.search(r"MEO .*(allocation|storage).*failed", result.stderr) or
                        "leaked" in result.stderr or "allocation accounting mismatch" in result.stderr):
                    raise RuntimeError(f"Android allocation failure {failure}: "
                                       f"{result.returncode}\n{result.stdout}{result.stderr}")
            else:
                raise RuntimeError("Android child allocation sweep exceeded its limit")
            saw_live_child_failure = False
            for live_failure in range(1, 128):
                run(*device, "shell", "rm", "-f", remote + "/child.pid")
                command = f"cd {shlex.quote(remote)} && ./process_live_probe {live_failure}"
                result = subprocess.run([str(x) for x in [*device, "shell", command]],
                                        capture_output=True, text=True, timeout=30)
                command = (f"if [ -f {shlex.quote(remote + '/child.pid')} ]; then "
                           f"read pid < {shlex.quote(remote + '/child.pid')}; "
                           "if kill -0 \"$pid\" 2>/dev/null; then echo alive; else echo reaped; fi; "
                           "else echo absent; fi")
                state = run(*device, "shell", command)
                if state == "alive":
                    raise RuntimeError("Android child survived allocation-failure cleanup")
                if state not in ("absent", "reaped"):
                    raise RuntimeError(f"Unexpected Android child state: {state}")
                saw_live_child_failure |= state == "reaped" and result.returncode == 1
                if result.returncode == 0 and result.stdout.strip() == "value:120" and not result.stderr:
                    break
                if (result.returncode != 1 or
                        not re.search(r"MEO .*(allocation|storage).*failed", result.stderr) or
                        "leaked" in result.stderr or "allocation accounting mismatch" in result.stderr):
                    raise RuntimeError(f"Android live-child allocation failure {live_failure}: "
                                       f"{result.returncode}\n{result.stdout}{result.stderr}")
            else:
                raise RuntimeError("Android live-child allocation sweep exceeded its limit")
            if not saw_live_child_failure:
                raise RuntimeError("Android allocation sweep did not fail after the child started")
            print(f"PASS Android {abi} child launch, isolation, cleanup and "
                  f"{failure - 1 + live_failure - 1} allocation failures",
                  flush=True)
        finally:
            run(*device, "shell", "rm", "-f", remote + "/program", remote + "/static",
                remote + "/libmeoprobe.so", remote + "/filesystem", remote + "/process",
                remote + "/process_probe", remote + "/process_live_probe", remote + "/high_fd",
                remote + "/context_fatal", remote + "/context_parallel", remote + "/no-shebang", remote + "/child.pid",
                remote + "/meo-write-text-example.txt")
            run(*device, "shell", "rmdir", remote)


if __name__ == "__main__":
    main()
