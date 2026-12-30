#!/usr/bin/env python3
"""Exercise two generated Meo stacks on one thread with test-only state swapping."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests.support.paths import input_path

import argparse
import os
import re
import shutil
import sys
import tempfile

if __package__:
    from .run_coroutine_platform_probe import ROOT, compiler_base, run
    from .coroutine_auto_fixture import lower_fixture
else:
    from tests.concurrency.coroutines.run_coroutine_platform_probe import ROOT, compiler_base, run
    from tests.concurrency.coroutines.coroutine_auto_fixture import lower_fixture


FIXTURES = ROOT / "tests"
SOURCE = FIXTURES / "concurrency/coroutines/providers/coroutine_interleaved_probe.c"
EXPECTED = [
    "0", "true", "inner finally", "1", "true", "inner finally",
    "100", "task finally", "true", "200", "subsequent finally",
    "101", "task finally", "true", "201", "subsequent finally",
    "PASS interleaved owners, exception frames, catch contexts and allocation ledger",
]
CLEANUP_FIRST = [
    "0", "true", "inner finally", "100", "task finally", "true",
    "200", "subsequent finally", "1", "true", "inner finally",
    "101", "task finally", "true", "201", "subsequent finally",
    "PASS interleaved owners, exception frames, catch contexts and allocation ledger",
]
PROPAGATION = [
    "0 try", "1 try", "100 catch", "101 catch", "0 finally", "0 expired",
    "1 finally", "1 expired",
    "PASS interleaved explicit propagation, owners and allocation ledger",
]
PROPAGATION_CLEANUP_FIRST = [
    "0 try", "1 try", "100 catch", "0 finally", "0 expired",
    "101 catch", "1 finally", "1 expired",
    "PASS interleaved explicit propagation, owners and allocation ledger",
]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="host Clang executable")
    generated = parser.add_mutually_exclusive_group(required=True)
    generated.add_argument("--compiler", help="Meo compiler for the generated fixture")
    generated.add_argument("--program", type=Path, help="already-generated C fixture")
    experiment = parser.add_mutually_exclusive_group()
    experiment.add_argument("--propagation", action="store_true",
                            help="run the hand-written explicit-propagation experiment")
    experiment.add_argument("--generated-tasks", action="store_true",
                            help="run the generated explicit-status two-task experiment")
    experiment.add_argument("--auto-tasks", action="store_true",
                            help="run the fixture-specific automatic-status two-task experiment")
    parser.add_argument("--original-program", type=Path,
                        help="untransformed C fixture, required with --auto-tasks --program")
    parser.add_argument("--sanitizers", action="store_true", help="enable ASan/UBSan on Linux/macOS")
    args = parser.parse_args()
    windows = os.name == "nt"
    mac = sys.platform == "darwin"
    if not (windows or mac or sys.platform.startswith("linux")):
        parser.error("unsupported host")
    if windows and args.sanitizers:
        parser.error("Windows sanitizer mode is not supported by this probe")
    if args.original_program and not (args.auto_tasks and args.program):
        parser.error("--original-program requires --auto-tasks --program")
    if args.auto_tasks and args.program and not args.original_program:
        parser.error("--auto-tasks --program requires --original-program")
    base = compiler_base(args.cc, windows)
    env = dict(os.environ)
    env.pop("MEO_PROBE_FAIL_ALLOCATION", None)
    env.pop("MEO_PROBE_FINALIZER_FAILURE", None)
    env.pop("MEO_GENERATED_TASK_FAILURE", None)
    env.pop("MEO_GENERATED_TASK_ACTUAL_FATAL", None)
    env.pop("MEO_GENERATED_TASK_SECONDARY", None)

    with tempfile.TemporaryDirectory(prefix="meo-interleaved-") as directory:
        directory = Path(directory)
        program = directory / ("runtime.c" if args.propagation else "program.c")
        original_program = directory / "original.c"
        if args.compiler:
            compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
            source = input_path('exception_cleanup.meo' if args.propagation else 'coroutine_auto_tasks.meo' if args.auto_tasks else 'coroutine_generated_tasks.meo' if args.generated_tasks else 'coroutine_interleaved.meo')
            header = source.with_suffix(".h")
            if args.auto_tasks:
                original_result = run([compiler, "--emit-c", "--c-header", header, source,
                                       original_program], env)
                if original_result.returncode:
                    raise RuntimeError(f"untransformed fixture generation failed:\n"
                                       f"{original_result.stdout}\n{original_result.stderr}")
                lowered = directory / "lowered.meo"
                lowered.write_text(lower_fixture(source.read_text(encoding="utf-8")), encoding="utf-8")
                source = lowered
            command = [compiler, "--emit-c"]
            if not args.propagation:
                command += ["--c-header", header]
            result = run([*command, source, program], env)
            if result.returncode:
                raise RuntimeError(f"Meo fixture generation failed:\n{result.stdout}\n{result.stderr}")
        else:
            shutil.copyfile(args.program, program)
            if args.auto_tasks:
                shutil.copyfile(args.original_program, original_program)
        if args.propagation:
            (directory / "program.c").write_text('#include "coroutine_propagation_stacks.h"\n', encoding="utf-8")
        exe = directory / ("probe.exe" if windows else "probe")
        flags = ["-std=c11", "-isystem", str(directory), "-I", str(FIXTURES)]
        if args.propagation:
            flags.append("-DMEO_PROBE_EXPLICIT_PROPAGATION")
        if args.generated_tasks or args.auto_tasks:
            flags.append("-DMEO_PROBE_GENERATED_COORDINATED")
        if args.auto_tasks:
            flags.append("-DMEO_PROBE_AUTO_TASKS")
        libs = [] if windows else ["-pthread", "-lm"]

        def build(extra):
            result = run([*base, *flags, *extra, SOURCE, "-o", exe, *libs], env)
            if result.returncode:
                raise RuntimeError(f"Interleaved probe build failed:\n{result.stdout}\n{result.stderr}")
            if result.stderr:
                print(result.stderr.strip(), flush=True)

        def success(label, cleanup_first=False):
            result = run([exe, *(["--cleanup-first"] if cleanup_first else [])], env)
            output = result.stdout + result.stderr
            expected = ((PROPAGATION_CLEANUP_FIRST if cleanup_first else PROPAGATION)
                        if args.propagation else (CLEANUP_FIRST if cleanup_first else EXPECTED))
            if (result.returncode or result.stdout.splitlines() != expected or
                    any(marker in output for marker in
                        ("ERROR: AddressSanitizer", "LeakSanitizer", "runtime error:"))):
                raise RuntimeError(f"{label} failed ({result.returncode}):\n{output}")
            print("PASS " + label, flush=True)
            if result.stderr:
                print(result.stderr.strip(), flush=True)

        def failure(label, diagnostic, marker=None):
            result = run([exe], env, disable_core=True)
            if (result.returncode == 0 or diagnostic not in result.stderr or
                    (marker is not None and marker not in result.stderr)):
                raise RuntimeError(f"{label} was not detected ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print("PASS " + label, flush=True)

        if args.generated_tasks or args.auto_tasks:
            def fatal_common_evidence(result):
                armed = re.search(r"generated fatal armed: task=1 next=(\d+) peer=0 yields=2 caught=1", result.stderr)
                hit = re.search(r"generated fatal injection hit: task=1 attempt=(\d+) malloc-record-size=[1-9][0-9]*", result.stderr)
                return (result.returncode == 1 and not result.stdout and
                        "MEO exception storage failed" in result.stderr and
                        re.search(r"suspended allocations at exit: [1-9][0-9]*\b", result.stderr) and
                        "suspended task 0 at exit: yields=2 completed=0 caught=1" in result.stderr and
                        armed and hit and armed.group(1) == hit.group(1))

            def fatal_evidence(result):
                peer = re.search(r"suspended task 0 origin allocations at exit: ([0-9]+)\b", result.stderr)
                return fatal_common_evidence(result) and peer and int(peer.group(1)) > 0

            def exercise_generated(label):
                warnings = set()
                for part in ((None, "1", "2", "3", "4", "5", "6") if args.auto_tasks else (None, "1", "2")):
                    for secondary in ((0, 1) if args.auto_tasks else (0,)):
                        case_env = dict(env)
                        if part is not None:
                            case_env["MEO_GENERATED_TASK_FAILURE"] = part
                        if secondary:
                            case_env["MEO_GENERATED_TASK_SECONDARY"] = "1"
                        result = run([exe], case_env)
                        secondary_count = (1 if part in ("1", "2", "5", "6") else 2) if secondary else 0
                        if (result.returncode or
                                result.stdout.splitlines() != ["PASS generated coordinated task cleanup"] or
                                result.stderr.count("MEO secondary exception in finally: Failure") != secondary_count or
                                any(marker in result.stderr for marker in
                                    ("ERROR: AddressSanitizer", "LeakSanitizer", "runtime error:"))):
                            raise RuntimeError(f"{label} failure={part} secondary={secondary} "
                                               f"failed ({result.returncode}):\n{result.stdout}\n{result.stderr}")
                        warnings.update(line for line in result.stderr.splitlines()
                                        if "WARNING: ASan" in line)
                print(f"PASS generated coordinated tasks {label}", flush=True)
                for warning in sorted(warnings):
                    print(warning, flush=True)

            for optimization in ("-O0", "-O2"):
                build([optimization, "-DMEO_RUNTIME_VALIDATE"])
                exercise_generated(optimization)
                actual_env = dict(env, MEO_GENERATED_TASK_ACTUAL_FATAL="1")
                result = run([exe], actual_env)
                if not fatal_evidence(result):
                    raise RuntimeError(f"generated fatal diagnostic {optimization} failed "
                                       f"({result.returncode}):\n{result.stdout}\n{result.stderr}")
                peer = re.search(r"suspended task 0 origin allocations at exit: (\d+)", result.stderr)
                print(f"PASS generated suspended-task fatal diagnostic {optimization} "
                      f"(task 0 origin live={peer.group(1)}; known gap)", flush=True)
            build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_BREAK_GENERATED_ORIGIN"])
            result = run([exe], dict(env, MEO_GENERATED_TASK_ACTUAL_FATAL="1"), disable_core=True)
            if (not fatal_common_evidence(result) or fatal_evidence(result) or
                    "suspended task 0 origin allocations at exit: 0" not in result.stderr):
                raise RuntimeError(f"generated origin negative control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print("PASS generated origin negative control (positive global, zero peer rejected)", flush=True)
            controls = [
                    ("PARTIAL", "generated task cleanup incomplete: live=1"),
                    ("FINALLY", "generated task finalizer, catch or status mismatch")]
            if args.auto_tasks:
                controls.append(("NATIVE", "generated task cleanup incomplete: live=1"))
                controls.append(("NATIVE_COUNT", "generated task finalizer, catch or status mismatch"))
            for flag, diagnostic in controls:
                build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_BREAK_GENERATED_" + flag])
                broken_env = dict(env, MEO_GENERATED_TASK_FAILURE="2")
                result = run([exe], broken_env, disable_core=True)
                if result.returncode == 0 or diagnostic not in result.stderr:
                    raise RuntimeError(f"generated {flag.lower()} negative control failed "
                                       f"({result.returncode}):\n{result.stdout}\n{result.stderr}")
                print(f"PASS generated {flag.lower()} negative control", flush=True)
            if args.auto_tasks:
                lowered_program = directory / "lowered.c"
                shutil.copyfile(program, lowered_program)
                shutil.copyfile(original_program, program)
                build(["-O2", "-DMEO_RUNTIME_VALIDATE"])
                unlowered_env = dict(env, MEO_GENERATED_TASK_FAILURE="1")
                result = run([exe], unlowered_env, disable_core=True)
                if result.returncode == 0 or "generated task did not reach the modeled failure" not in result.stderr:
                    raise RuntimeError(f"untransformed status negative control failed ({result.returncode}):\n"
                                       f"{result.stdout}\n{result.stderr}")
                print("PASS untransformed status negative control", flush=True)
                shutil.copyfile(lowered_program, program)
            if args.sanitizers:
                env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if mac else "1") + ":halt_on_error=1"
                env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
                build(["-O1", "-g", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_ASAN",
                       "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                       "-fno-sanitize-recover=all"])
                exercise_generated("ASan/UBSan")
            return

        for optimization in ("-O0", "-O2"):
            build([optimization, "-DMEO_RUNTIME_VALIDATE"])
            success(("interleaved explicit propagation " if args.propagation else
                     "interleaved generated runtime ") + optimization)
            success("cleanup with another live task " + optimization, cleanup_first=True)
        build(["-O2"])
        success(("interleaved explicit propagation" if args.propagation else
                 "interleaved generated runtime") + " without validation")
        for flag in (("OWNER",) if args.propagation else ("OWNER", "FRAME", "CATCH")):
            build(["-O2", "-DMEO_PROBE_BREAK_" + flag + "_SWAP"])
            failure(flag.lower() + " state-swap negative control", "task execution state mismatch on resume")
        if args.propagation:
            build(["-O2", "-DMEO_PROBE_BREAK_PROPAGATION"])
            failure("catch state negative control", "catch state changed across suspension")
        build(["-O2", "-DMEO_PROBE_BREAK_RELEASE"])
        failure("allocation ledger negative control", "interleaved runtime cleanup failed: live=1")
        for flag, diagnostic in (
                ("OMIT_SUSPENDED_ROOTS", "weak reference count does not match live weak handles"),
                ("DUPLICATE_ROOT", "cleanup owner occurs on multiple stacks"),
                ("DUPLICATE_STRONG", "object has multiple strong owners"),
                ("DUPLICATE_STATIC", "object has multiple strong owners"),
                ("STATIC_ROOT", "cleanup owner also occurs in static registry"),
                ("REGISTRY_CYCLE", "suspended owner stack registry contains a cycle"),
                ("WEAK_COUNT", "weak reference count does not match live weak handles")):
            build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_" + flag])
            failure(flag.lower() + " negative control", diagnostic)
        if args.propagation:
            build(["-O2", "-DMEO_RUNTIME_VALIDATE"])
            oom_env = dict(env, MEO_PROBE_FAIL_ALLOCATION="3")
            result = run([exe], oom_env)
            if (result.returncode != 1 or "MEO object allocation failed" not in result.stderr or
                    "suspended allocations at exit: 2" not in result.stderr):
                raise RuntimeError(f"Suspended-task allocation-failure control did not expose the expected gap "
                                   f"({result.returncode}):\n{result.stdout}\n{result.stderr}")
            print("PASS suspended-task allocation-failure leak diagnostic (known gap)", flush=True)

            def coordinated_fatal(label):
                for mode, points, output in (
                        ("--fatal-start", (3, 4), ["0 try"]),
                        ("--fatal-peer", (5, 6), ["0 try", "1 try"]),
                        ("--fatal-catch", (7, 8), ["0 try", "1 try", "100 catch"])):
                    for point in points:
                        fatal_env = dict(env, MEO_PROBE_FAIL_ALLOCATION=str(point))
                        result = run([exe, mode], fatal_env)
                        expected = output + ["PASS test-only coordinated fatal cleanup"]
                        if (result.returncode or result.stdout.splitlines() != expected or
                                any(marker in result.stderr for marker in
                                    ("suspended allocations at exit:", "AddressSanitizer: ",
                                     "LeakSanitizer", "runtime error:"))):
                            raise RuntimeError(f"{label} {mode} failure {point} failed ({result.returncode}):\n"
                                               f"{result.stdout}\n{result.stderr}")
                    print(f"PASS coordinated fatal cleanup {label} {mode}", flush=True)

            for optimization in ("-O0", "-O2"):
                build([optimization, "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_COORDINATED_FATAL"])
                coordinated_fatal(optimization)
            for flag, diagnostic in (
                    ("FINALLY", "fatal cleanup did not run finalizers exactly once"),
                    ("ALLOC", "fatal cleanup attempted allocation")):
                build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_COORDINATED_FATAL",
                       "-DMEO_PROBE_BREAK_FATAL_" + flag])
                broken_env = dict(env, MEO_PROBE_FAIL_ALLOCATION="3")
                result = run([exe, "--fatal-start"], broken_env, disable_core=True)
                if result.returncode == 0 or diagnostic not in result.stderr:
                    raise RuntimeError(f"fatal {flag.lower()} negative control failed ({result.returncode}):\n"
                                       f"{result.stdout}\n{result.stderr}")
                print("PASS fatal " + flag.lower() + " negative control", flush=True)
            build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_COORDINATED_FATAL",
                   "-DMEO_PROBE_BREAK_FATAL_EXCEPTION"])
            broken_env = dict(env, MEO_PROBE_FAIL_ALLOCATION="7")
            result = run([exe, "--fatal-catch"], broken_env, disable_core=True)
            if result.returncode == 0 or "fatal cleanup incomplete: live=2" not in result.stderr:
                raise RuntimeError(f"fatal exception-leak negative control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print("PASS fatal exception-leak negative control", flush=True)

            def finalizer_actions(label):
                outcomes = {
                    None: "2 0 2 0 6",
                    "all": "0 2 0 2 4",
                    "1": "1 1 2 0 6",
                    "2": "2 0 1 1 5",
                    "3": "2 0 1 1 6",
                    "4": "1 1 2 0 6",
                    "5": "2 0 1 1 5",
                    "6": "2 0 1 1 6",
                }
                for mode, point, output, failures in (
                        ("--fatal-start", 3, ["0 try"], (None, "all")),
                        ("--fatal-peer", 5, ["0 try", "1 try"], (None, "all")),
                        ("--fatal-catch", 7, ["0 try", "1 try", "100 catch"], tuple(outcomes))):
                    for failure_at in failures:
                        fatal_env = dict(env, MEO_PROBE_FAIL_ALLOCATION=str(point))
                        if failure_at is not None:
                            fatal_env["MEO_PROBE_FINALIZER_FAILURE"] = failure_at
                        result = run([exe, mode], fatal_env)
                        expected = output + ["finalizer outcomes: " + outcomes[failure_at],
                                             "PASS test-only coordinated fatal cleanup"]
                        if (result.returncode or result.stdout.splitlines() != expected or
                                any(marker in result.stderr for marker in
                                    ("suspended allocations at exit:", "AddressSanitizer: ",
                                     "LeakSanitizer", "runtime error:"))):
                            raise RuntimeError(f"{label} {mode} finalizer failure {failure_at} failed "
                                               f"({result.returncode}):\n{result.stdout}\n{result.stderr}")
                    print(f"PASS fatal finalizer actions {label} {mode}", flush=True)

            for optimization in ("-O0", "-O2"):
                build([optimization, "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_COORDINATED_FATAL",
                       "-DMEO_PROBE_FATAL_FINALIZER_ACTIONS"])
                finalizer_actions(optimization)
            build(["-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_COORDINATED_FATAL",
                   "-DMEO_PROBE_FATAL_FINALIZER_ACTIONS", "-DMEO_PROBE_BREAK_FINALIZER_RESOURCE"])
            broken_env = dict(env, MEO_PROBE_FAIL_ALLOCATION="7")
            result = run([exe, "--fatal-catch"], broken_env, disable_core=True)
            if result.returncode == 0 or "fatal cleanup incomplete: live=1" not in result.stderr:
                raise RuntimeError(f"finalizer leak negative control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print("PASS fatal finalizer leak negative control", flush=True)
        if args.sanitizers:
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if mac else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            build(["-O1", "-g", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_ASAN", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"])
            success(("interleaved explicit propagation" if args.propagation else
                     "interleaved generated runtime") + " ASan/UBSan")
            success("cleanup with another live task ASan/UBSan", cleanup_first=True)
            if args.propagation:
                build(["-O1", "-g", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_ASAN",
                       "-DMEO_PROBE_COORDINATED_FATAL", "-fsanitize=address,undefined",
                       "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"])
                coordinated_fatal("ASan/UBSan")
                build(["-O1", "-g", "-DMEO_RUNTIME_VALIDATE", "-DMEO_PROBE_ASAN",
                       "-DMEO_PROBE_COORDINATED_FATAL", "-DMEO_PROBE_FATAL_FINALIZER_ACTIONS",
                       "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                       "-fno-sanitize-recover=all"])
                finalizer_actions("ASan/UBSan")


if __name__ == "__main__":
    main()
