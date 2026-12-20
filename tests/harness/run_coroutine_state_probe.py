#!/usr/bin/env python3
"""Exercise opt-in runtime state bookkeeping with two actual generated stacks.

The switch backend and scheduler remain test-only. A separate control
bypasses the coroutine boundary to reproduce the original fatal gap.
"""

import argparse
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile

from run_coroutine_interleaved_probe import CLEANUP_FIRST, EXPECTED, FIXTURES, SOURCE
from run_coroutine_platform_probe import compiler_base, run


def fatal_common_evidence(result):
    lines = result.stderr.splitlines()
    return (result.returncode == 1 and
            "VO4 exception storage failed" in lines and
            "fatal injection armed with task 0 suspended" in lines and
            "task 0 coroutine at exit: yields=1 completed=0 suspended=1" in lines and
            re.search(r"^suspended allocations at exit: [1-9][0-9]*$", result.stderr, re.MULTILINE))


def fatal_evidence(result):
    peer = re.search(r"^suspended task 0 origin allocations at exit: ([0-9]+)$",
                     result.stderr, re.MULTILINE)
    return bool(fatal_common_evidence(result) and peer and int(peer.group(1)) > 0)


def prepare_program(args, directory, env):
    program = directory / "program.c"
    if args.compiler:
        compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
        fixture = FIXTURES / "coroutine_state.vo4"
        result = run([compiler, "--emit-c", "--c-header", fixture.with_suffix(".h"),
                      fixture, program], env)
        if result.returncode:
            raise RuntimeError(f"fixture generation failed:\n{result.stdout}\n{result.stderr}")
    else:
        shutil.copyfile(args.program, program)
    return program


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True)
    generated = parser.add_mutually_exclusive_group(required=True)
    generated.add_argument("--compiler", help="Vo4 compiler for the generated fixture")
    generated.add_argument("--program", type=Path, help="already-generated C fixture")
    parser.add_argument("--sanitizers", action="store_true")
    args = parser.parse_args()
    windows = os.name == "nt"
    if windows and args.sanitizers:
        parser.error("Windows sanitizers are not supported by this probe")
    env = dict(os.environ)
    for key in ("VO_PROBE_FAIL_ALLOCATION", "VO_PROBE_FINALIZER_FAILURE",
                "VO_GENERATED_TASK_FAILURE", "VO_GENERATED_TASK_ACTUAL_FATAL",
                "VO_GENERATED_TASK_SECONDARY", "VO_CO_TEST_FATAL_PEER", "VO_CO_CASE"):
        env.pop(key, None)
    base = compiler_base(args.cc, windows)
    with tempfile.TemporaryDirectory(prefix="vo4-coroutine-state-") as temp:
        directory = Path(temp)
        program = prepare_program(args, directory, env)
        exe = directory / ("probe.exe" if windows else "probe")

        def build(flags):
            command = [*base, "-std=c11", "-DVO4_INTERNAL_COROUTINE_STATE",
                       "-DVO_CO_TEST_RELEASE_STATUS",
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
                    result.stderr.count("VO4 native resource release failed\n") != 1 or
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
                result = run([exe], dict(env, VO_CO_CASE=case))
                if (result.returncode != int(fatal) or
                        result.stdout.splitlines() != expected + [f"retired both stacks: {case} live=0"] or
                        result.stderr.count("VO4 exception storage failed\n") !=
                        int(fatal) or
                        result.stderr.count("VO4 secondary exception in finally: OutOfMemoryException\n") !=
                        int(case in ("persistent", "cleanup-oom", "pending-oom")) or
                        result.stderr.count("VO4 native resource release failed\n") != int(case != "ready") or
                        result.stderr.count("VO4 secondary exception in finally: Failure\n") !=
                        int(case in ("secondary", "fatal-secondary")) or
                        any(s in result.stderr for s in ("ERROR: AddressSanitizer",
                                                        "LeakSanitizer", "runtime error:"))):
                    raise RuntimeError(f"{label} {case} failed ({result.returncode}):\n"
                                       f"{result.stdout}\n{result.stderr}")
            print("PASS " + label + " including cancellation and fatal unwind", flush=True)

        for optimization in ("-O0", "-O2"):
            build([optimization, "-DVO4_RUNTIME_VALIDATE"])
            success("generated stacks and lifecycle " + optimization)
        build(["-O2"])
        success("generated stacks without validation")
        for flag, diagnostic in (("OWNER_SWAP", "task execution state mismatch on resume"),
                                 ("FRAME_SWAP", "task execution state mismatch on resume"),
                                 ("CATCH_SWAP", "task execution state mismatch on resume"),
                                 ("RELEASE", "interleaved runtime cleanup failed: live=1")):
            build(["-O2", "-DVO_PROBE_BREAK_" + flag])
            result = run([exe], env, disable_core=True)
            if result.returncode == 0 or diagnostic not in result.stderr:
                raise RuntimeError(f"{flag} negative control failed:\n{result.stdout}\n{result.stderr}")
            print("PASS " + flag + " negative control", flush=True)
        result = run([*base, "-std=c11", "-DVO4_INTERNAL_COROUTINE_STATE",
                      "-DVO4_LIBRARY_RUNTIME", "-fsyntax-only", program], env)
        if (result.returncode == 0 or
                "Experimental coroutine state is not supported in library contexts" not in result.stderr):
            raise RuntimeError(f"library gate failed:\n{result.stdout}\n{result.stderr}")
        print("PASS unsupported library context fails clearly", flush=True)
        build(["-O2", "-DVO4_RUNTIME_VALIDATE"])
        result = run([exe], dict(env, VO_CO_TEST_FATAL_PEER="1"))
        if not fatal_evidence(result):
            raise RuntimeError(f"actual fatal gap control failed:\n{result.stdout}\n{result.stderr}")
        global_count = re.search(r"^suspended allocations at exit: (\d+)$", result.stderr, re.MULTILINE)
        peer_count = re.search(r"^suspended task 0 origin allocations at exit: (\d+)$",
                               result.stderr, re.MULTILINE)
        print(f"PASS unprotected fatal gap control (global live={global_count.group(1)}, "
              f"task 0 origin live={peer_count.group(1)}; task 0 still suspended)", flush=True)
        build(["-O2", "-DVO4_RUNTIME_VALIDATE", "-DVO_PROBE_BREAK_GENERATED_ORIGIN"])
        result = run([exe], dict(env, VO_CO_TEST_FATAL_PEER="1"), disable_core=True)
        if (not fatal_common_evidence(result) or fatal_evidence(result) or
                not re.search(r"^suspended task 0 origin allocations at exit: 0$",
                              result.stderr, re.MULTILINE)):
            raise RuntimeError(f"origin negative control failed ({result.returncode}):\n"
                               f"{result.stdout}\n{result.stderr}")
        global_count = re.search(r"^suspended allocations at exit: (\d+)$", result.stderr, re.MULTILINE)
        print(f"PASS origin negative control (global live={global_count.group(1)}, "
              "task 0 origin live=0 rejected)", flush=True)
        if args.sanitizers:
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if sys.platform == "darwin" else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            build(["-O1", "-g", "-DVO4_RUNTIME_VALIDATE", "-DVO_PROBE_ASAN",
                   "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                   "-fno-sanitize-recover=all"])
            success("generated stacks ASan/UBSan")


if __name__ == "__main__":
    main()
