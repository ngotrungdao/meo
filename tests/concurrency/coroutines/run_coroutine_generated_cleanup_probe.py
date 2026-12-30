#!/usr/bin/env python3
"""Exercise an explicit-status Meo fixture through existing generated cleanup paths."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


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
SOURCE = FIXTURES / "concurrency/coroutines/providers/coroutine_generated_cleanup_probe.c"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="host Clang executable")
    generated = parser.add_mutually_exclusive_group(required=True)
    generated.add_argument("--compiler", help="Meo compiler for the fixture")
    generated.add_argument("--program", type=Path, help="already-generated C fixture")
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
    with tempfile.TemporaryDirectory(prefix="meo-generated-cleanup-") as directory:
        directory = Path(directory)
        program = directory / "program.c"
        exe = directory / ("probe.exe" if windows else "probe")
        if args.compiler:
            compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
            source = FIXTURES / "concurrency/coroutines/providers/coroutine_generated_cleanup.meo"
            result = run([compiler, "--emit-c", "--c-header", source.with_suffix(".h"),
                          source, program], env)
            if result.returncode:
                raise RuntimeError(f"fixture generation failed:\n{result.stdout}\n{result.stderr}")
        else:
            shutil.copyfile(args.program, program)

        def build(flags):
            result = run([*base, "-std=c11", "-isystem", directory, "-I", FIXTURES,
                          "-DMEO_RUNTIME_VALIDATE", *flags, SOURCE, "-o", exe, *libs], env)
            if result.returncode:
                raise RuntimeError(f"probe build failed:\n{result.stdout}\n{result.stderr}")
            if result.stderr:
                print(result.stderr.strip(), flush=True)

        def exercise(label):
            for stage, part in ((-1, 0), (0, 1), (0, 2), (1, 1), (1, 2), (2, 1)):
                for secondary in (0, 1):
                    result = run([exe, stage, part, secondary], env)
                    expected = [str(0 if stage == -1 else 91),
                                "77" if secondary else "allocated value",
                                "PASS generated cleanup adapter"]
                    stderr = ("MEO secondary exception in finally: Failure\n"
                              if secondary and stage == -1 else "")
                    if result.returncode or result.stdout.splitlines() != expected or result.stderr != stderr:
                        raise RuntimeError(f"{label} stage={stage} part={part} secondary={secondary} "
                                           f"failed ({result.returncode}):\n{result.stdout}\n{result.stderr}")
            print(f"PASS generated cleanup adapter {label}", flush=True)

        def generated_fatal(label):
            result = run([exe, "-1", "0", "0", "generated-fatal"], env)
            if (result.returncode != 1 or result.stdout or
                    result.stderr != "MEO exception storage failed\n"
                                     "generated fatal control: finalizers skipped, ledger empty\n"):
                raise RuntimeError(f"generated fatal diagnostic {label} failed "
                                   f"({result.returncode}):\n{result.stdout}\n{result.stderr}")
            print(f"PASS generated fatal diagnostic {label} (known gap)", flush=True)

        for optimization in ("-O0", "-O2"):
            build([optimization])
            exercise(optimization)
            generated_fatal(optimization)
        for flag, arguments, diagnostic in (
                ("CHECKED_FREE", ["1", "2", "0"], "generated cleanup incomplete: live=1"),
                ("FINALIZER_EVENT", ["-1", "0", "0"], "wrong finalizer or catch counts")):
            build(["-O2", "-DMEO_PROBE_BREAK_" + flag])
            result = run([exe, *arguments], env, disable_core=True)
            if result.returncode == 0 or diagnostic not in result.stderr:
                raise RuntimeError(f"{flag} negative control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print("PASS " + flag.lower() + " negative control", flush=True)
        if args.sanitizers:
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if mac else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            build(["-O1", "-g", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"])
            exercise("ASan/UBSan")
            generated_fatal("ASan/UBSan")


if __name__ == "__main__":
    main()
