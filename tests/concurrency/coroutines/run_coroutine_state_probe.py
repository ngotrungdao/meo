#!/usr/bin/env python3
"""Exercise opt-in runtime state bookkeeping with two actual generated stacks.

The switch backend and scheduler remain test-only. A separate control
bypasses the coroutine boundary to verify emergency containment.
"""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import re
import shutil
import sys
import tempfile

from tests.concurrency.coroutines.run_coroutine_interleaved_probe import CLEANUP_FIRST, EXPECTED, FIXTURES, SOURCE
from tests.concurrency.coroutines.run_coroutine_platform_probe import compiler_base, run


def containment(exe, env):
    for mode, diagnostic in (
            ("owners", "cyclic ownership chain"), ("statics", "cyclic ownership chain"),
            ("missing", "missing cleanup boundary"), ("frames", "cyclic exception frames"),
            ("invalidation", "incomplete ownership invalidation"),
            ("mismatch", "exception frame mismatch"),
            ("detached", "missing coroutine boundary"),
            ("unprotected", "unprotected coroutine stack")):
        result = run([exe, "--contain", mode], env, disable_core=True)
        if (result.returncode != 125 or result.stdout or
                result.stderr != f"MEO emergency stop: {diagnostic}\n"):
            raise RuntimeError(f"{mode} containment failed ({result.returncode}): {result.stderr}")
    print("PASS eight emergency stops without callbacks or exit hooks", flush=True)


def prepare_program(args, directory, env):
    program = directory / "program.c"
    if args.compiler:
        compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
        fixture = FIXTURES / "concurrency/coroutines/providers/coroutine_state.meo"
        result = run([compiler, "--emit-c", "--c-header", fixture.with_suffix(".h"),
                      fixture, program], env)
        if result.returncode:
            raise RuntimeError(f"fixture generation failed:\n{result.stdout}\n{result.stderr}")
    else:
        shutil.copyfile(args.program, program)
    return program


def containment_evidence(result, broken):
    peer = re.search(r"^suspended task 0 origin allocations before injection: (\d+)$",
                     result.stderr, re.MULTILINE)
    return (result.returncode == 125 and peer is not None and (int(peer[1]) == 0) == broken
            and "fatal injection armed with task 0 suspended" in result.stderr
            and "MEO emergency stop: unprotected coroutine stack" in result.stderr
            and "at exit:" not in result.stderr)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True)
    generated = parser.add_mutually_exclusive_group(required=True)
    generated.add_argument("--compiler", help="Meo compiler for the generated fixture")
    generated.add_argument("--program", type=Path, help="already-generated C fixture")
    parser.add_argument("--sanitizers", action="store_true")
    args = parser.parse_args()
    windows = os.name == "nt"
    if windows and args.sanitizers:
        parser.error("Windows sanitizers are not supported by this probe")
    env = dict(os.environ)
    for key in ("MEO_PROBE_FAIL_ALLOCATION", "MEO_PROBE_FINALIZER_FAILURE",
                "MEO_GENERATED_TASK_FAILURE", "MEO_GENERATED_TASK_ACTUAL_FATAL",
                "MEO_GENERATED_TASK_SECONDARY", "MEO_CO_TEST_FATAL_PEER", "MEO_CO_CASE"):
        env.pop(key, None)
    base = compiler_base(args.cc, windows)
    with tempfile.TemporaryDirectory(prefix="meo-coroutine-state-") as temp:
        directory = Path(temp)
        program = prepare_program(args, directory, env)
        exe = directory / ("probe.exe" if windows else "probe")

        def build(flags):
            command = [*base, "-std=c11", "-DMEO_INTERNAL_COROUTINE_STATE",
                       "-DMEO_CO_TEST_RELEASE_STATUS",
                       "-isystem", directory, "-I", FIXTURES, *flags, SOURCE,
                       "-o", exe, *([] if windows else ["-pthread", "-lm"])]
            result = run(command, env)
            if result.returncode:
                raise RuntimeError(f"build failed: {command}\n{result.stdout}\n{result.stderr}")
            if result.stderr:
                print(result.stderr.strip(), flush=True)

        def success(label):
            for arguments, expected in (([], EXPECTED), (["--cleanup-first"], CLEANUP_FIRST)):
                result = run([exe, *arguments], env)
                if (result.returncode or result.stdout.splitlines() != expected or
                    result.stderr.count("MEO native resource release failed\n") != 1 or
                    any(s in result.stderr for s in ("ERROR: AddressSanitizer",
                                                     "LeakSanitizer", "runtime error:"))):
                    raise RuntimeError(f"{label} {arguments} failed ({result.returncode}):\n"
                                       f"{result.stdout}\n{result.stderr}")
                if result.stderr:
                    print(result.stderr.strip(), flush=True)
            cleanup = ["inner finally", "task finally"]
            peer = ["1", "true", "inner finally", "101", "task finally", "true", "201", "subsequent finally"]
            for case, expected, fatal in (
                    ("ready", peer, False),
                    ("try", cleanup + peer, False),
                    ("catch", ["0", "true"] + cleanup + peer, False),
                    ("pending", ["0", "true"] + cleanup + peer, False),
                    ("secondary", cleanup + peer, False),
                    ("startup", cleanup, True),
                    ("fatal", ["1", "true"] + cleanup * 2, True),
                    ("fatal-secondary", ["1", "true"] + cleanup * 2, True),
                    ("priority", ["1", "true"] + cleanup * 2, True),
                    ("persistent", ["1", "true"] + cleanup * 2, True),
                    ("fatal-catch", ["0", "true", "inner finally", "1", "true"] +
                     cleanup + ["task finally"], True),
                    ("cleanup-oom", cleanup + peer, False),
                    ("pending-oom", ["0", "true", "inner finally", "100", "task finally",
                                     "true", "200", "subsequent finally"] + peer, False)):
                result = run([exe], dict(env, MEO_CO_CASE=case))
                if (result.returncode != int(fatal) or
                        result.stdout.splitlines() != expected + [f"retired both stacks: {case} live=0"] or
                        result.stderr.count("MEO exception storage failed\n") !=
                        int(fatal) or
                        result.stderr.count("MEO secondary exception in finally: OutOfMemoryException\n") !=
                        int(case in ("persistent", "cleanup-oom", "pending-oom")) or
                        result.stderr.count("MEO native resource release failed\n") != int(case != "ready") or
                        result.stderr.count("MEO secondary exception in finally: Failure\n") !=
                        int(case in ("secondary", "fatal-secondary")) or
                        any(s in result.stderr for s in ("ERROR: AddressSanitizer",
                                                        "LeakSanitizer", "runtime error:"))):
                    raise RuntimeError(f"{label} {case} failed ({result.returncode}):\n"
                                       f"{result.stdout}\n{result.stderr}")
            print("PASS " + label + " including cancellation and fatal unwind", flush=True)

        for optimization in ("-O0", "-O2"):
            build([optimization, "-DMEO_RUNTIME_VALIDATE"])
            success("generated stacks and lifecycle " + optimization)
        build(["-O2"])
        success("generated stacks without validation")
        containment(exe, env)
        for flag, diagnostic in (("OWNER_SWAP", "task execution state mismatch on resume"),
                                 ("FRAME_SWAP", "task execution state mismatch on resume"),
                                 ("CATCH_SWAP", "task execution state mismatch on resume"),
                                 ("RELEASE", "interleaved runtime cleanup failed: live=1")):
            build(["-O2", "-DMEO_PROBE_BREAK_" + flag])
            result = run([exe], env, disable_core=True)
            if result.returncode == 0 or diagnostic not in result.stderr:
                raise RuntimeError(f"{flag} negative control failed:\n{result.stdout}\n{result.stderr}")
            print("PASS " + flag + " negative control", flush=True)
        result = run([*base, "-std=c11", "-DMEO_INTERNAL_COROUTINE_STATE",
                      "-DMEO_LIBRARY_RUNTIME", "-fsyntax-only", program], env)
        if (result.returncode == 0 or
                "Experimental coroutine state is not supported in library contexts" not in result.stderr):
            raise RuntimeError(f"library gate failed:\n{result.stdout}\n{result.stderr}")
        print("PASS unsupported library context fails clearly", flush=True)
        build(["-O2", "-DMEO_RUNTIME_VALIDATE"])
        containment(exe, env)
        for broken in (False, True):
            if broken:
                build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_BREAK_GENERATED_ORIGIN"])
            result = run([exe], dict(env, MEO_CO_TEST_FATAL_PEER="1"), disable_core=True)
            if not containment_evidence(result, broken):
                raise RuntimeError(f"unprotected stack control failed ({result.returncode}): {result.stderr}")
        print("PASS unprotected stack containment and peer attribution control", flush=True)
        if args.sanitizers:
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if sys.platform == "darwin" else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            build(["-O1", "-g", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_ASAN",
                   "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                   "-fno-sanitize-recover=all"])
            success("generated stacks ASan/UBSan")


if __name__ == "__main__":
    main()
