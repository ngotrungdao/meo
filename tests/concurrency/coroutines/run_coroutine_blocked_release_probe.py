#!/usr/bin/env python3
"""Probe test-only tracking while a synchronous native release is blocked."""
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


SOURCE = ROOT / "tests" / "distribution/release/providers/coroutine_blocked_release_probe.c"
LIBRARY_SOURCE = ROOT / "tests" / "stdlib/packages/providers/coroutine_blocked_library_probe.c"
RETIREMENT_SOURCE = ROOT / "tests" / "concurrency/coroutines/providers/coroutine_retirement_probe.c"
FIXTURE = ROOT / "tests" / "distribution/release/providers/coroutine_blocked_release_generated.meo"
EXPECTED = "PASS blocked release tracks both detached resources and completes cleanup"
EXPECTED_FATAL = "PASS actual fatal cleanup waits for native release and completes"
EXPECTED_LIBRARY = "PASS blocked library fatal poisons only its context and preserves outputs"
EXPECTED_RETIREMENT = "PASS reclamation waits for the record reader before freeing"
EXPECTED_ACQUIRE_FIRST = "PASS reader acquisition wins before retirement"
EXPECTED_RETIRE_FIRST = "PASS retirement rejects a waiting reader"
EXPECTED_TWO_READERS = "PASS retirement waits for both readers"
FATAL_DIAGNOSTIC = "MEO native view invalid, read-only, or out of bounds\n"
ALLOCATION_DIAGNOSTIC = "MEO object allocation failed\n"
ALLOCATION_SIGNATURE = "static MeoObject *meo_allocate_object(const MeoTypeInfo *type) {\n"
RECLAIM_SIGNATURE = "                type->release_fields(object);\n        #ifdef MEO_RUNTIME_VALIDATE\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="host Clang executable")
    generated = parser.add_mutually_exclusive_group(required=True)
    generated.add_argument("--compiler", help="Meo compiler for generating the runtime")
    generated.add_argument("--program", type=Path, help="already-generated C runtime")
    parser.add_argument("--sanitizers", action="store_true", help="also run ASan/UBSan")
    parser.add_argument("--thread-sanitizer", action="store_true", help="also run ThreadSanitizer")
    args = parser.parse_args()
    windows = os.name == "nt"
    if not (windows or sys.platform == "darwin" or sys.platform.startswith("linux")):
        parser.error("unsupported host")
    if windows and (args.sanitizers or args.thread_sanitizer):
        parser.error("Windows sanitizer mode is not supported by this probe")
    base = compiler_base(args.cc, windows)
    env = dict(os.environ)
    with tempfile.TemporaryDirectory(prefix="meo-blocked-release-") as directory:
        directory = Path(directory)
        program = directory / "program.c"
        if args.compiler:
            compiler = Path(shutil.which(args.compiler) or args.compiler).resolve()
            result = run([compiler, "--emit-c", "--c-header", FIXTURE.with_suffix(".h"),
                          FIXTURE, program], env)
            if result.returncode:
                raise RuntimeError(f"runtime generation failed:\n{result.stdout}\n{result.stderr}")
        else:
            shutil.copyfile(args.program, program)
        generated_source = program.read_text(encoding="utf-8")
        if generated_source.count(ALLOCATION_SIGNATURE) != 1:
            raise RuntimeError("generated allocation instrumentation point not found exactly once")
        if generated_source.count(RECLAIM_SIGNATURE) != 1:
            raise RuntimeError("generated reclamation instrumentation point not found exactly once")
        generated_source = generated_source.replace(
            ALLOCATION_SIGNATURE, ALLOCATION_SIGNATURE + "    probe_note_allocation_type(type);\n")
        generated_source = generated_source.replace(
            RECLAIM_SIGNATURE,
            "                type->release_fields(object);\n"
            "#ifdef MEO_PROBE_RETIREMENT\n    probe_before_reclaim_free(node);\n#endif\n"
            "        #ifdef MEO_RUNTIME_VALIDATE\n")
        program.write_text(generated_source, encoding="utf-8")
        exe = None
        build_number = 0
        flags = ["-std=c11", "-DMEO_RUNTIME_VALIDATE", "-isystem", str(directory)]
        libs = [] if windows else ["-pthread", "-lm"]

        def build(extra, library=False, retirement=False):
            nonlocal exe, build_number
            build_number += 1
            exe = directory / (f"probe-{build_number}.exe" if windows else f"probe-{build_number}")
            source = RETIREMENT_SOURCE if retirement else LIBRARY_SOURCE if library else SOURCE
            mode = (["-DMEO_PROBE_RETIREMENT"] if retirement else
                    ["-DMEO_LIBRARY_RUNTIME"] if library else [])
            result = run([*base, *flags, *mode, *extra, source, "-o", exe, *libs], env)
            if result.returncode:
                raise RuntimeError(f"probe build failed:\n{result.stdout}\n{result.stderr}")
            if result.stderr:
                print(result.stderr.strip(), flush=True)

        def success(label):
            result = run([exe], env)
            if result.returncode or result.stdout.splitlines() != [EXPECTED] or result.stderr:
                raise RuntimeError(f"{label} failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print(f"PASS {label}", flush=True)
            fatal = run([exe, "--fatal"], env)
            if fatal.returncode != 1 or fatal.stdout.splitlines() != [EXPECTED_FATAL] or fatal.stderr:
                raise RuntimeError(f"{label} fatal path failed ({fatal.returncode}):\n"
                                   f"{fatal.stdout}\n{fatal.stderr}")
            print(f"PASS {label} fatal path", flush=True)
            generated_fatal = run([exe, "--generated-fatal"], env)
            if (generated_fatal.returncode != 1 or
                    generated_fatal.stdout.splitlines() != [EXPECTED_FATAL] or
                    generated_fatal.stderr != FATAL_DIAGNOSTIC):
                raise RuntimeError(f"{label} generated fatal path failed "
                                   f"({generated_fatal.returncode}):\n"
                                   f"{generated_fatal.stdout}\n{generated_fatal.stderr}")
            print(f"PASS {label} generated fatal path", flush=True)
            allocation = run([exe, "--generated-allocation"], env)
            if (allocation.returncode != 1 or allocation.stdout.splitlines() != [EXPECTED_FATAL] or
                    allocation.stderr != ALLOCATION_DIAGNOSTIC):
                raise RuntimeError(f"{label} generated allocation path failed "
                                   f"({allocation.returncode}):\n{allocation.stdout}\n{allocation.stderr}")
            print(f"PASS {label} generated allocation path", flush=True)

        def library_success(label):
            result = run([exe], env)
            if (result.returncode or result.stdout.splitlines() != [EXPECTED_LIBRARY] or
                    result.stderr != FATAL_DIAGNOSTIC):
                raise RuntimeError(f"{label} library path failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print(f"PASS {label} library path", flush=True)
            allocation = run([exe, "--allocation"], env)
            if (allocation.returncode or allocation.stdout.splitlines() != [EXPECTED_LIBRARY] or
                    allocation.stderr != ALLOCATION_DIAGNOSTIC):
                raise RuntimeError(f"{label} library allocation path failed "
                                   f"({allocation.returncode}):\n{allocation.stdout}\n{allocation.stderr}")
            print(f"PASS {label} library allocation path", flush=True)

        def retirement_success(label):
            for option, expected in ((None, EXPECTED_RETIREMENT),
                                     ("--acquire-first", EXPECTED_ACQUIRE_FIRST),
                                     ("--retire-first", EXPECTED_RETIRE_FIRST),
                                     ("--two-readers", EXPECTED_TWO_READERS)):
                result = run([exe] + ([option] if option else []), env)
                if result.returncode or result.stdout.splitlines() != [expected] or result.stderr:
                    raise RuntimeError(f"{label} retirement {option} failed ({result.returncode}):\n"
                                       f"{result.stdout}\n{result.stderr}")
                print(f"PASS {label} retirement {option or 'held-reader'}", flush=True)

        def broken_wait_control(label, option="--acquire-first"):
            result = run([exe, option], env)
            if (result.returncode != 1 or result.stdout or
                    result.stderr != "retirement bypassed an active reader lease\n"):
                raise RuntimeError(f"{label} broken-wait control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print(f"PASS {label} broken-wait negative control", flush=True)

        for optimization in ("-O0", "-O2"):
            build([optimization])
            success(f"blocked-release {optimization}")
            build([optimization], library=True)
            library_success(f"blocked-release {optimization}")
            build([optimization], retirement=True)
            retirement_success(f"blocked-release {optimization}")
        for flag in ("MEO_PROBE_OMIT_DETACHED", "MEO_PROBE_RETIRE_EARLY"):
            build(["-O2", "-D" + flag])
            result = run([exe], env)
            if result.returncode == 0 or "in-progress reclamation record incomplete" not in result.stderr:
                raise RuntimeError(f"{flag} negative control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print(f"PASS {flag} negative control", flush=True)
            fatal = run([exe, "--fatal"], env)
            if fatal.returncode != 97 or "fatal cleanup observation failed" not in fatal.stderr:
                raise RuntimeError(f"{flag} fatal negative control failed ({fatal.returncode}):\n"
                                   f"{fatal.stdout}\n{fatal.stderr}")
            print(f"PASS {flag} fatal negative control", flush=True)
            generated_fatal = run([exe, "--generated-fatal"], env)
            if (generated_fatal.returncode != 97 or
                    "fatal cleanup observation failed" not in generated_fatal.stderr or
                    FATAL_DIAGNOSTIC not in generated_fatal.stderr):
                raise RuntimeError(f"{flag} generated fatal negative control failed "
                                   f"({generated_fatal.returncode}):\n"
                                   f"{generated_fatal.stdout}\n{generated_fatal.stderr}")
            print(f"PASS {flag} generated fatal negative control", flush=True)
            allocation = run([exe, "--generated-allocation"], env)
            if (allocation.returncode != 97 or
                    "fatal cleanup observation failed" not in allocation.stderr or
                    ALLOCATION_DIAGNOSTIC not in allocation.stderr):
                raise RuntimeError(f"{flag} generated allocation negative control failed "
                                   f"({allocation.returncode}):\n{allocation.stdout}\n{allocation.stderr}")
            print(f"PASS {flag} generated allocation negative control", flush=True)
            build(["-O2", "-D" + flag], library=True)
            library = run([exe], env)
            if (library.returncode == 0 or
                    "library reclamation record incomplete" not in library.stderr or
                    FATAL_DIAGNOSTIC not in library.stderr):
                raise RuntimeError(f"{flag} library negative control failed ({library.returncode}):\n"
                                   f"{library.stdout}\n{library.stderr}")
            print(f"PASS {flag} library negative control", flush=True)
            library_allocation = run([exe, "--allocation"], env)
            if (library_allocation.returncode == 0 or
                    "library reclamation record incomplete" not in library_allocation.stderr or
                    ALLOCATION_DIAGNOSTIC not in library_allocation.stderr):
                raise RuntimeError(f"{flag} library allocation negative control failed "
                                   f"({library_allocation.returncode}):\n"
                                   f"{library_allocation.stdout}\n{library_allocation.stderr}")
            print(f"PASS {flag} library allocation negative control", flush=True)
        for library in (False, True):
            build(["-O2", "-DMEO_PROBE_WRONG_ALLOCATION_TARGET"], library=library)
            option = "--allocation" if library else "--generated-allocation"
            result = run([exe, option], env, disable_core=True)
            if result.returncode == 0 or "allocation injection target mismatch" not in result.stderr:
                raise RuntimeError(f"wrong allocation target control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print(f"PASS {'library' if library else 'application'} allocation-target negative control",
                  flush=True)
        build(["-O2", "-DMEO_PROBE_NO_RETIRE_GUARD"], retirement=True)
        result = run([exe], env)
        if result.returncode == 0 or "reclamation completed while reader held a record" not in result.stderr:
            raise RuntimeError(f"unguarded retirement control failed ({result.returncode}):\n"
                               f"{result.stdout}\n{result.stderr}")
        print("PASS unguarded retirement negative control", flush=True)
        build(["-O2", "-DMEO_PROBE_LATE_ACQUISITION"], retirement=True)
        result = run([exe, "--acquire-first"], env)
        if result.returncode == 0 or "reader registered after record retirement" not in result.stderr:
            raise RuntimeError(f"late acquisition control failed ({result.returncode}):\n"
                               f"{result.stdout}\n{result.stderr}")
        print("PASS late acquisition negative control", flush=True)
        build(["-O2", "-DMEO_PROBE_SKIP_READER_WAIT"], retirement=True)
        broken_wait_control("blocked-release")
        build(["-O2", "-DMEO_PROBE_STOP_AFTER_ONE"], retirement=True)
        broken_wait_control("blocked-release two-reader", "--two-readers")
        if args.sanitizers:
            env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if sys.platform == "darwin" else "1") + ":halt_on_error=1"
            env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
            build(["-O1", "-g", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"])
            success("blocked-release ASan/UBSan")
            build(["-O1", "-g", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"], library=True)
            library_success("blocked-release ASan/UBSan")
            build(["-O1", "-g", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all"], retirement=True)
            retirement_success("blocked-release ASan/UBSan")
            build(["-O1", "-g", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all",
                   "-DMEO_PROBE_SKIP_READER_WAIT"], retirement=True)
            broken_wait_control("blocked-release ASan/UBSan")
            build(["-O1", "-g", "-fsanitize=address,undefined",
                   "-fno-omit-frame-pointer", "-fno-sanitize-recover=all",
                   "-DMEO_PROBE_STOP_AFTER_ONE"], retirement=True)
            broken_wait_control("blocked-release ASan/UBSan two-reader", "--two-readers")
        if args.thread_sanitizer:
            env["TSAN_OPTIONS"] = "halt_on_error=1:exitcode=66"
            tsan_flags = ["-O1", "-g", "-fsanitize=thread", "-fno-omit-frame-pointer"]
            build(tsan_flags)
            success("blocked-release ThreadSanitizer")
            build(tsan_flags, library=True)
            library_success("blocked-release ThreadSanitizer")
            build(tsan_flags, retirement=True)
            retirement_success("blocked-release ThreadSanitizer")
            build([*tsan_flags, "-DMEO_PROBE_SKIP_READER_WAIT"], retirement=True)
            broken_wait_control("blocked-release ThreadSanitizer")
            build([*tsan_flags, "-DMEO_PROBE_STOP_AFTER_ONE"], retirement=True)
            broken_wait_control("blocked-release ThreadSanitizer two-reader", "--two-readers")
            build([*tsan_flags, "-DMEO_PROBE_RELAXED_SYNC"])
            result = run([exe], env)
            if result.returncode == 0 or "WARNING: ThreadSanitizer: data race" not in result.stderr:
                raise RuntimeError(f"ThreadSanitizer negative control failed ({result.returncode}):\n"
                                   f"{result.stdout}\n{result.stderr}")
            print("PASS ThreadSanitizer missing-synchronization negative control", flush=True)


if __name__ == "__main__":
    main()
