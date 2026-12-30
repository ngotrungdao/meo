#!/usr/bin/env python3
"""Probe candidate stack switching; this is not a concurrency implementation."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import shutil
import signal
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
SOURCE = ROOT / "tests" / "concurrency/coroutines/providers/coroutine_platform_probe.c"


def compiler_base(cc, windows):
    cc = Path(shutil.which(cc) or cc).resolve()
    base = [cc]
    if windows:
        bundle = cc.parent.parent.parent
        base += ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 "--sysroot=" + str(bundle / "mingw"),
                 "--ld-path=" + str(bundle / "llvm" / "bin" / "ld.lld.exe"),
                 "-rtlib=libgcc", "-static"]
    return base


def run(command, env, disable_core=False):
    def no_core():
        import resource
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))

    return subprocess.run([str(x) for x in command], cwd=ROOT, env=env,
                          stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          encoding="utf-8", errors="replace", timeout=60,
                          preexec_fn=no_core if disable_core and os.name != "nt" else None)


def require_success(result, expected, runtime=False):
    if result.returncode or expected not in result.stdout:
        raise RuntimeError(f"Command {result.args!r} failed ({result.returncode}):\n"
                           f"{result.stdout}\n{result.stderr}")
    if runtime:
        lines = result.stdout.splitlines()
        expected_lines = ["retained", "true", "37", "runtime finally", "true",
                          "limit caught", "true", "limit finally"]
        if not any(lines[index:index + len(expected_lines)] == expected_lines
                   for index in range(len(lines))):
            raise RuntimeError(f"Generated runtime output mismatch:\n{result.stdout}\n{result.stderr}")
        if not any(line.startswith("PASS generated runtime exception, finally and ownership cleanup; "
                                   "manual stack check: ") for line in lines):
            raise RuntimeError(f"Missing generated runtime cleanup result:\n{result.stdout}\n{result.stderr}")
    print(result.stdout.strip(), flush=True)
    if result.stderr:
        print(result.stderr.strip(), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="host Clang executable")
    parser.add_argument("--sanitizers", action="store_true",
                        help="also try ASan/UBSan fiber hooks on Linux/macOS")
    generated = parser.add_mutually_exclusive_group()
    generated.add_argument("--compiler", help="Meo compiler for generated-runtime integration")
    generated.add_argument("--program", type=Path, help="already-generated C runtime fixture")
    args = parser.parse_args()
    windows = os.name == "nt"
    mac = sys.platform == "darwin"
    if not (windows or mac or sys.platform.startswith("linux")):
        parser.error("unsupported host")
    if windows and args.sanitizers:
        parser.error("Windows sanitizer mode is not supported by this probe")
    base = compiler_base(args.cc, windows)
    env = dict(os.environ)
    with tempfile.TemporaryDirectory(prefix="meo-coroutine-platform-") as directory:
        runtime = bool(args.compiler or args.program)
        runtime_flags = []
        if runtime:
            program = Path(directory) / "program.c"
            if args.compiler:
                compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
                fixture = ROOT / "tests" / "concurrency/coroutines/providers/coroutine_runtime_exception.meo"
                header = fixture.with_suffix(".h")
                result = run([compiler, "--emit-c", "--c-header", header, fixture, program], env)
                if result.returncode:
                    raise RuntimeError(f"Meo runtime fixture generation failed:\n"
                                       f"{result.stdout}\n{result.stderr}")
            else:
                shutil.copyfile(args.program, program)
            runtime_flags = ["-DMEO_PROBE_GENERATED_RUNTIME", "-DMEO_RUNTIME_VALIDATE",
                             "-isystem", str(program.parent)]
        exe = Path(directory) / ("probe.exe" if windows else "probe")
        for optimization in ("-O0", "-O2"):
            command = [*base, "-std=c11", optimization, "-Wall", "-Wextra", *runtime_flags,
                       SOURCE, "-o", exe, *([] if windows else ["-pthread", "-lm"])]
            build = run(command, env)
            if build.returncode:
                raise RuntimeError(f"Candidate build failed; this platform/backend is not verified:\n"
                                   f"{build.stdout}\n{build.stderr}")
            if build.stderr:
                print(build.stderr.strip(), flush=True)
            print(f"Candidate {optimization}:", flush=True)
            expected = ("PASS Windows fiber" if windows else
                        "PASS macOS arm64 candidate" if mac else "PASS ucontext")
            require_success(run([exe], env), expected, runtime)
        if mac and not runtime:
            for define, diagnostic in (
                    ("MEO_PROBE_BREAK_FPCR", "first switch failed: phase=1"),
                    ("MEO_PROBE_BREAK_FPSR", "first switch failed: phase=1"),
                    ("MEO_PROBE_BREAK_GPR", "second switch failed: phase=2 flags=64"),
                    ("MEO_PROBE_BREAK_REGISTER", "second switch failed: phase=2 flags=64")):
                command = [*base, "-std=c11", "-O2", "-D" + define,
                           SOURCE, "-o", exe, "-pthread", "-lm"]
                build = run(command, env)
                if build.returncode:
                    raise RuntimeError(f"Negative control build failed:\n{build.stdout}\n{build.stderr}")
                control = run([exe], env, disable_core=True)
                if control.returncode == 0 or diagnostic not in control.stderr:
                    raise RuntimeError(f"{define} control did not fail as expected:\n"
                                       f"{control.stdout}\n{control.stderr}")
                print(f"PASS {define} negative control", flush=True)
            build = run([*base, "-std=c11", "-O2", SOURCE, "-o", exe, "-pthread", "-lm"], env)
            if build.returncode:
                raise RuntimeError(f"Guard-control build failed:\n{build.stdout}\n{build.stderr}")
        guard = run([exe, "guard"], env, disable_core=True)
        if windows:
            expected_fault = guard.returncode in (0xC0000005, -1073741819)
        elif mac:
            expected_fault = guard.returncode in (-signal.SIGSEGV, -signal.SIGBUS)
        else:
            expected_fault = guard.returncode == -signal.SIGSEGV
        if not expected_fault or "guard-control: writing protected page" not in guard.stderr:
            raise RuntimeError(f"Guard control did not fault as expected ({guard.returncode}):\n"
                               f"{guard.stdout}\n{guard.stderr}")
        print("PASS protected-page negative control (not stack-overflow recovery)", flush=True)
        guard = run([exe, "stack-guard"], env, disable_core=True)
        if windows:
            expected_fault = guard.returncode in (0xC00000FD, -1073741571)
        elif mac:
            expected_fault = guard.returncode in (-signal.SIGSEGV, -signal.SIGBUS)
        else:
            expected_fault = guard.returncode == -signal.SIGSEGV
        if (not expected_fault or
                "stack-guard-control: exhausted 32 alternate-stack frames" not in guard.stderr):
            raise RuntimeError(f"Alternate-stack guard control did not fault as expected "
                               f"({guard.returncode}):\n{guard.stdout}\n{guard.stderr}")
        print("PASS actual alternate-stack overflow fault (not recovery)", flush=True)
        if runtime:
            broken = Path(directory) / ("broken-check.exe" if windows else "broken-check")
            build = run([*base, "-std=c11", "-O2", *runtime_flags, "-DMEO_PROBE_BREAK_STACK_CHECK",
                         SOURCE, "-o", broken, *([] if windows else ["-pthread", "-lm"])], env)
            if build.returncode:
                raise RuntimeError(f"Stack-check negative control build failed:\n"
                                   f"{build.stdout}\n{build.stderr}")
            control = run([broken], env, disable_core=True)
            if windows:
                expected_fault = control.returncode in (0xC00000FD, -1073741571)
            elif mac:
                expected_fault = control.returncode in (-signal.SIGSEGV, -signal.SIGBUS)
            else:
                expected_fault = control.returncode == -signal.SIGSEGV
            if (not expected_fault or
                    "stack-limit-control: manual check disabled" not in control.stderr):
                raise RuntimeError(f"Stack-check negative control failed ({control.returncode}):\n"
                                   f"{control.stdout}\n{control.stderr}")
            print("PASS disabled manual stack-check negative control", flush=True)
        if args.sanitizers:
            sanitized = Path(directory) / "probe-sanitized"
            command = [*base, "-std=c11", "-O1", "-g", "-DMEO_PROBE_ASAN", *runtime_flags,
                       "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                       "-fno-sanitize-recover=all", SOURCE, "-o", sanitized, "-pthread", "-lm"]
            build = run(command, env)
            if build.returncode:
                raise RuntimeError(f"Sanitizer candidate build failed:\n{build.stdout}\n{build.stderr}")
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if mac else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            result = run([sanitized], env)
            output = result.stdout + result.stderr
            if ("ERROR: AddressSanitizer" in output or
                    "runtime error:" in output or "LeakSanitizer" in output):
                raise RuntimeError(f"Sanitizer diagnostics:\n{result.stdout}\n{result.stderr}")
            require_success(result, "PASS macOS arm64 candidate" if mac else "PASS ucontext", runtime)
            control = run([sanitized, "asan-control"], env)
            if (control.returncode == 0 or
                    "heap-use-after-free" not in control.stdout + control.stderr):
                raise RuntimeError("ASan negative control did not detect use-after-free:\n"
                                   f"{control.stdout}\n{control.stderr}")
            print("PASS ASan heap-use-after-free negative control", flush=True)
            control = run([sanitized, "asan-stack-control"], env, disable_core=True)
            output = control.stdout + control.stderr
            if (control.returncode == 0 or "stack-buffer-overflow" not in output or
                    "asan-control: writing beyond switched-stack buffer" not in output):
                raise RuntimeError("ASan switched-stack negative control was not detected:\n"
                                   f"{output}")
            print("PASS ASan switched-stack overflow negative control", flush=True)
            print("PASS sanitized switch probe" +
                  ("; ASan ucontext support may be incomplete" if not mac else ""), flush=True)


if __name__ == "__main__":
    main()
