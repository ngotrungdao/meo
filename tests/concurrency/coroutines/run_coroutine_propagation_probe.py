#!/usr/bin/env python3
"""Compare a hand-written explicit-propagation experiment with Meo exceptions."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests.support.paths import input_path

import argparse
import os
import shutil
import sys
import tempfile

if __package__:
    from .run_coroutine_platform_probe import ROOT, compiler_base, run
else:
    from tests.concurrency.coroutines.run_coroutine_platform_probe import ROOT, compiler_base, run


FIXTURES = ROOT / "tests"
SOURCE = FIXTURES / "concurrency/coroutines/providers/coroutine_propagation_probe.c"
CASES = {
    "rethrow": ("exception_rethrow", "12\n", ""),
    "finally-throw": ("exception_finally_throw", "1\n", "MEO secondary exception in finally: Failure\n"),
    "cleanup": ("exception_cleanup", "9\ntrue\n", ""),
    "managed": ("exception_finally_managed_return", "return finally\nreturned\n", ""),
    "managed-throw": (None, "", ""),
    "owned": (None, "", ""),
    "owned-throw": (None, "", ""),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="host Clang executable")
    generated = parser.add_mutually_exclusive_group(required=True)
    generated.add_argument("--compiler", help="Meo compiler for runtime and reference fixtures")
    generated.add_argument("--program", type=Path, help="C emitted from exception_cleanup.meo")
    parser.add_argument("--sanitizers", action="store_true", help="enable ASan/UBSan on Linux/macOS")
    args = parser.parse_args()
    windows = os.name == "nt"
    mac = sys.platform == "darwin"
    if not (windows or mac or sys.platform.startswith("linux")):
        parser.error("unsupported host")
    if windows and args.sanitizers:
        parser.error("Windows sanitizer mode is not supported by this probe")
    base = compiler_base(args.cc, windows)
    env = dict(os.environ)
    libs = [] if windows else ["-pthread", "-lm"]

    with tempfile.TemporaryDirectory(prefix="meo-propagation-") as directory:
        directory = Path(directory)
        program = directory / "program.c"
        exe = directory / ("probe.exe" if windows else "probe")
        flags = ["-std=c11", "-isystem", str(directory), "-DMEO_RUNTIME_VALIDATE"]

        def checked(command, label):
            result = run(command, env)
            if result.returncode:
                raise RuntimeError(f"{label} failed ({result.returncode}):\n{result.stdout}\n{result.stderr}")
            return result

        def build(source, extra):
            checked([*base, *flags, *extra, source, "-o", exe, *libs], "probe build")

        def emit(name):
            checked([compiler, "--emit-c", input_path(name + '.meo'), program], "Meo generation")

        def verify(result, name, stdout, stderr):
            if result.returncode or result.stdout != stdout or result.stderr != stderr:
                raise RuntimeError(f"{name} failed ({result.returncode}):\n"
                                   f"stdout: {result.stdout!r}\nstderr: {result.stderr!r}")

        if args.compiler:
            compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
            for name, (fixture, stdout, stderr) in CASES.items():
                if fixture is None:
                    continue
                emit(fixture)
                build(program, ["-O2"])
                verify(run([exe], env), fixture, stdout, stderr)
                print("PASS existing Meo reference " + name, flush=True)
                build(FIXTURES / "memory/allocations/providers/allocation_probe.c", ["-O2"])
                for failure in range(1, 65):
                    result = run([exe, failure], env)
                    if result.returncode == 0:
                        verify(result, fixture, stdout, stderr)
                        print(f"PASS existing {name}: {failure - 1} allocation failures", flush=True)
                        break
                    if (result.returncode != 1 or
                            not any(message in result.stderr for message in
                                    ("allocation failed", "weak handle acquisition failed",
                                     "exception storage failed")) or
                            "allocation accounting mismatch" in result.stderr or
                            "live allocation at exit" in result.stderr):
                        raise RuntimeError(f"{fixture} allocation failure {failure} failed "
                                           f"({result.returncode}):\n{result.stdout}\n{result.stderr}")
                else:
                    raise RuntimeError(f"{fixture} allocation sweep exceeded its limit")
            emit("exception_cleanup")
        else:
            shutil.copyfile(args.program, program)

        def exercise(label, extra):
            build(SOURCE, extra)
            for name, (_, stdout, stderr) in CASES.items():
                verify(run([exe, name], env), name, stdout, stderr)
            print("PASS explicit propagation " + label, flush=True)

        for optimization in ("-O0", "-O2"):
            exercise(optimization, [optimization])

        def sweep(label):
            for name in CASES:
                for failure in range(1, 33):
                    result = run([exe, name, failure], env)
                    if result.returncode == 0:
                        verify(result, name, CASES[name][1], CASES[name][2])
                        if failure == 1:
                            raise RuntimeError(f"{name} did not exercise an allocation failure")
                        print(f"PASS {name} {label}: {failure - 1} allocation failures", flush=True)
                        break
                    if (result.returncode != 1 or
                            not any(message in result.stderr for message in
                                    ("allocation failed", "weak handle acquisition failed")) or
                            any(message in result.stderr for message in
                                ("allocation ledger:", "AddressSanitizer", "LeakSanitizer",
                                 "runtime error:"))):
                        raise RuntimeError(f"{name} allocation failure {failure} failed ({result.returncode}):\n"
                                           f"{result.stdout}\n{result.stderr}")
                else:
                    raise RuntimeError(f"{name} allocation sweep exceeded its limit")

        sweep("-O2")
        build(SOURCE, ["-O2", "-DMEO_PROBE_BREAK_CLEANUP"])
        control = run([exe, "managed"], env)
        if control.returncode != 98 or "allocation ledger: 1 live blocks" not in control.stderr:
            raise RuntimeError(f"Leak control failed ({control.returncode}):\n{control.stdout}\n{control.stderr}")
        print("PASS intentional leak negative control", flush=True)
        if args.sanitizers:
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if mac else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            exercise("ASan/UBSan", ["-O1", "-g", "-fsanitize=address,undefined",
                                    "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"])
            sweep("ASan/UBSan")


if __name__ == "__main__":
    main()
