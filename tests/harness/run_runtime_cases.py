#!/usr/bin/env python3
"""Run runtime fixtures and their allocation-failure sweeps."""

import argparse
import json
import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"
sys.path.insert(0, str(FIXTURES))
from test_support import run_command, windows_clang_environment


CASES = Path(__file__).with_name("runtime_cases.json")
SOURCE_ROOTS = {
    "weak_returns": ROOT / "tests" / "runtime" / "weak_returns",
    "weak_lifetime": ROOT / "tests" / "runtime" / "weak_lifetime",
    "examples": ROOT / "examples",
}
ALLOCATION_FAILURE = re.compile(
    r"^VO4 ((embedded )?object allocation|embedded list allocation|map allocation|"
    r"set allocation|weak handle acquisition|string allocation|task allocation|exception storage) failed$",
    re.MULTILINE | re.IGNORECASE,
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    backend = parser.add_mutually_exclusive_group(required=True)
    backend.add_argument("--cc", type=Path)
    backend.add_argument("--clang", type=Path)
    parser.add_argument("--sysroot", type=Path, help="MinGW sysroot for the Windows Clang backend")
    parser.add_argument("--scratch", type=Path, required=True)
    parser.add_argument("--test-case", nargs="+")
    args = parser.parse_args()
    backend_env = None
    if args.clang and sys.platform == "win32":
        if not args.sysroot:
            parser.error("--clang on Windows requires --sysroot")
        clang = args.clang.resolve()
        backend_flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                         f"--sysroot={args.sysroot.resolve()}", f"--ld-path={clang.parent / 'ld.lld.exe'}",
                         "-rtlib=libgcc",
                         "-static", "-std=c99", "-Wl,--dynamicbase"]
        libraries = []
        backend_env = windows_clang_environment(clang)
    elif args.clang and sys.platform.startswith("linux"):
        if args.sysroot:
            parser.error("--sysroot is not supported on Linux")
        clang = args.clang.resolve()
        backend_flags, libraries = ["-std=c99"], ["-lm"]
        backend_env = dict(os.environ, VO4_CLANG=str(clang))
    elif args.clang:
        parser.error("Clang runtime fixtures are supported on Windows and Linux")
    elif args.sysroot:
        parser.error("--sysroot requires Windows --clang")
    elif sys.platform == "win32":
        backend_flags, libraries = ["-Wl,--dynamicbase"], []
    elif sys.platform.startswith("linux"):
        backend_flags, libraries = ["-std=c99"], ["-lm"]
    else:
        parser.error("Runtime fixture testing is supported on Windows and Linux")
    compiler = args.compiler.resolve()
    backend = (args.clang or args.cc).resolve()
    scratch = args.scratch.resolve()
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    if args.test_case is not None:
        selected = {name.casefold() for name in args.test_case}
        unknown = selected - {case["Name"].casefold() for case in cases}
        if unknown:
            parser.error("Unknown test case(s): " + ", ".join(sorted(unknown)))
        cases = [case for case in cases if case["Name"].casefold() in selected]

    probes = []
    try:
        for case in cases:
            name = case["Name"]
            root = SOURCE_ROOTS[case["FixtureRoot"]] if "FixtureRoot" in case else FIXTURES
            files = case.get("Sources", [name + ".vo4"])
            sources = [root.joinpath(*PureWindowsPath(filename).parts) for filename in files]
            headers = (["--c-header", sources[0].with_suffix(".h")]
                       if name in ("async_operation", "async_socket", "retained_callback", "callback_int64",
                                   "atomic_native",
                                   "async_file_pool", "isolate_overlap", "isolate_shutdown",
                                   "task_stack_growth") else [])
            status, text = run_command([compiler, "--emit-c", *headers, *sources, "program.c"], scratch)
            if status:
                raise RuntimeError(f"VO4 compilation failed for {name}: {text}")
            if text:
                print(text, flush=True)

            defines = []
            if name == "pending_return_library":
                defines.extend(["-DVO4_LIBRARY_RUNTIME", "-DVO4_PENDING_RETURN_LIBRARY"])
            if name == "retained_callback":
                defines.append("-DVO4_CALLBACK_PROBE")
                shutil.copy(FIXTURES / "retained_callback_probe.h", scratch)
            if name in ("tcp", "tcp_async", "tcp_flow"):
                defines.append("-DVO4_TCP_PROBE")
            if name == "async_socket":
                defines.append("-DVO4_SOCKET_PROBE")
                shutil.copy(ROOT / "compiler" / "runtime" / "socket_pilot.h", scratch)
                shutil.copy(FIXTURES / "async_socket_probe.h", scratch)
            if name in ("async_file", "async_file_pool"):
                (scratch / "async-input.txt").write_bytes(b"hello")
                (scratch / "async-large.txt").write_bytes(b"a" * 4095 + b"\xf0\x9f\x98\x80" + b"z" * 4096)
                (scratch / "async-empty.txt").write_bytes(b"")
                (scratch / "async-bad.txt").write_bytes(b"\xc3")
            if name == "async_file_pool":
                defines.extend(["-DVO4_FILE_POOL_PROBE", "-DVO4_FILE_WORKERS=1",
                                "-DVO4_FILE_REQUESTS=2", "-DVO4_FILE_BYTES=8192"])
            if name == "async_operation":
                defines.append("-DASYNC_OPERATION_PROBE")
                shutil.copy(FIXTURES / "async_operation_probe.h", scratch)
            if name == "task_stack_growth":
                defines.append("-DSTACK_GROWTH_PROBE")
            if "Workers" in case:
                defines.extend(["-DISOLATE_PROBE", f"-DVO4_WORKERS={case['Workers']}"])
                if name == "isolate_overlap":
                    defines.append("-DISOLATE_OVERLAP")
                if name == "isolate_limit":
                    defines.append("-DVO4_ISOLATE_LIMIT=2")
                if name == "isolate_shutdown":
                    defines.extend(["-DISOLATE_SHUTDOWN", "-DVO4_SHUTDOWN_WARNING_MS=10"])
                if name == "isolate_heap":
                    defines.append("-DVO4_ISOLATE_HEAP_BYTES=65536")
            if case.get("CollectionCleanupProbe"):
                defines.append("-DCOLLECTION_CLEANUP_PROBE")
            if case.get("CollectionReplacementProbe"):
                shutil.copyfile(FIXTURES / "collection_replacement_probe.h",
                                scratch / "collection_replacement_probe.h")
                defines.append("-DCOLLECTION_REPLACEMENT_PROBE")
            if case.get("RuntimeValidation"):
                defines.append("-DVO4_RUNTIME_VALIDATE")
            if "TaskStackBudgetMiB" in case:
                defines.append(f"-DVO4_TASK_STACK_BUDGET_MIB={case['TaskStackBudgetMiB']}")
            if "TaskStackMaxKiB" in case:
                defines.append(f"-DVO4_TASK_STACK_MAX_KIB={case['TaskStackMaxKiB']}")
            if "TaskStackChargeKiB" in case:
                defines.append(f"-DVO4_TASK_STACK_CHARGE_KIB={case['TaskStackChargeKiB']}")
            if "ProcessStackChargeKiB" in case:
                defines.append(f"-DVO4_PROCESS_STACK_CHARGE_KIB={case['ProcessStackChargeKiB']}")
            if case.get("EmptyBeforeCallocAfter"):
                defines.append(f"-DEXPECT_EMPTY_BEFORE_CALLOC_AFTER={case['EmptyBeforeCallocAfter']}")
            if case.get("OnlyOwnerBeforeWeakAfter"):
                defines.append(f"-DEXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER={case['OnlyOwnerBeforeWeakAfter']}")
            probe = scratch / f"probe-{name}.exe"
            probes.append(probe)
            extra = ["-lws2_32"] if (name == "async_socket" or "-DVO4_TCP_PROBE" in defines) and sys.platform == "win32" else []
            if name in ("callback_int64", "atomic_native"):
                extra.append(FIXTURES / (name + "_provider.c"))
            status, text = run_command([backend, *backend_flags, *defines, "-o", probe, "probe.c", *libraries, *extra],
                                       scratch, backend_env)
            if status:
                raise RuntimeError(f"Allocation probe build failed for {name}: {text}")
            if text:
                print(text, flush=True)
            probe_env = os.environ.copy()
            probe_env.pop("VO4_CLEANUP_BUDGET", None)
            if "CleanupBudget" in case:
                probe_env["VO4_CLEANUP_BUDGET"] = str(case["CleanupBudget"])

            def run_probe(*arguments):
                if "Workers" not in case:
                    return run_command([probe, *arguments], scratch, probe_env)
                result = subprocess.run([probe, *map(str, arguments)], cwd=scratch,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        text=True, timeout=15, env=probe_env)
                return result.returncode, result.stdout.rstrip("\r\n")

            status, text = run_probe()
            expected = case["Output"].replace("{source}", sources[0].as_posix())
            if case.get("Unordered"):
                actual_lines = sorted(text.split("\n"), key=str.casefold)
                expected_lines = sorted(expected.split("\n"), key=str.casefold)
                matches = actual_lines == expected_lines
            else:
                matches = text == expected
            if status != case["Status"] or not matches:
                raise RuntimeError(f"Unexpected status or output for {probe} ({status}): {text}")

            if case.get("SweepFaults", case["Status"] == 0 and "Workers" not in case):
                limit = case.get("AllocationLimit", 64)
                copy_failure_seen = False
                for failure in range(1, limit + 1):
                    status, text = run_probe(failure)
                    if name in ("retained_callback", "callback_int64"):
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.search(
                                r"^VO4 (callback allocation|operation allocation|worker pool allocation|"
                                r"object allocation|task allocation|weak handle acquisition|isolate startup|"
                                r"exception storage) failed$", text, re.MULTILINE):
                            continue
                        raise RuntimeError(f"Unexpected callback fault {failure} ({status}): {text}")
                    if name in ("tcp", "tcp_async"):
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.search(
                                r"^VO4 (operation allocation|worker pool allocation|string allocation|"
                                r"task allocation|object allocation|weak handle acquisition|native buffer allocation|exception storage) failed$",
                                text, re.MULTILINE):
                            continue
                        raise RuntimeError(f"Unexpected TCP fault {failure} ({status}): {text}")
                    if name == "async_socket":
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.fullmatch(
                                r"VO4 (operation allocation|worker pool allocation|isolate startup|"
                                r"task allocation|object allocation|weak handle acquisition|native buffer allocation) failed"
                                r"(?:\nVO4 uncaught exception 'IsolateException' at .+:\d+)?", text):
                            continue
                        raise RuntimeError(f"Unexpected socket fault {failure} ({status}): {text}")
                    if name == "async_file":
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.search(
                                r"^VO4 (operation allocation|worker pool allocation|string allocation|"
                                r"exception storage) failed$", text, re.MULTILINE):
                            continue
                        raise RuntimeError(f"Unexpected file fault {failure} ({status}): {text}")
                    if name == "async_operation":
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.fullmatch(
                                r"VO4 (operation allocation|worker pool allocation|isolate startup|"
                                r"task allocation|object allocation|weak handle acquisition) failed"
                                r"(?:\nowner cleanup)?", text):
                            continue
                        raise RuntimeError(f"Unexpected operation fault {failure} ({status}): {text}")
                    if name.startswith("channel") and status == 1 and re.search(
                            r"^VO4 (channel allocation|worker pool allocation|isolate startup) failed$", text, re.MULTILINE):
                        continue
                    if name == "isolate_fault" and status == 1 and re.fullmatch(
                            r"VO4 (worker pool allocation failed|isolate startup failed|"
                            r"(?:string allocation failed\n)?uncaught exception "
                            r"'(?:IsolateException|TaskResultCopyException)' at .+:\d+)", text):
                        continue
                    if name in ("tasks", "task_lifetime") and status == 1 and re.search(
                            r"^VO4 uncaught exception 'TaskResultCopyException' at .+:\d+$", text, re.MULTILINE):
                        continue
                    if name == "tasks":
                        if status == 0 and text == expected.replace("hello world", "copy failed", 1):
                            copy_failure_seen = True
                            continue
                        if status == 0 and (not copy_failure_seen or text != expected):
                            raise RuntimeError(f"Task copy failure or retry not verified: {text}")
                    if case["Status"] == 0 and status == 0:
                        if name.startswith("channel") and text != expected:
                            raise RuntimeError(f"Unexpected channel output at allocation {failure}: {text}")
                        break
                    if case.get("SweepFaults") and status == case["Status"] and text == expected:
                        break
                    if status != 1 or not ALLOCATION_FAILURE.search(text):
                        raise RuntimeError(f"Unexpected result injecting allocation failure {failure} into {name}: {text}")
                else:
                    raise RuntimeError(f"Allocation sweep exceeded its limit for {name}")
                if case.get("NoAllocations") and failure != 1:
                    raise RuntimeError(f"Unexpected allocation in {name}")
                print(f"PASS {name}, including {failure - 1} allocation failures", flush=True)
            else:
                print(f"PASS {name}", flush=True)
    finally:
        for probe in probes:
            if probe.exists():
                probe.unlink()


if __name__ == "__main__":
    main()
