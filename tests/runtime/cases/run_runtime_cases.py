#!/usr/bin/env python3
"""Run runtime fixtures and their allocation-failure sweeps."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import json
import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"

from tests.support.test_support import run_command, windows_clang_environment


CASES = Path(__file__).with_name("runtime_cases.json")
SOURCE_ROOTS = {
    "weak_returns": ROOT / "tests" / "runtime" / "weak_returns",
    "weak_lifetime": ROOT / "tests" / "runtime" / "weak_lifetime",
    "examples": ROOT / "examples",
}
ALLOCATION_FAILURE = re.compile(
    r"^MEO ((embedded )?object allocation|embedded list allocation|map allocation|"
    r"set allocation|weak handle acquisition|string allocation|task allocation|"
    r"native buffer allocation|exception storage) failed$",
    re.MULTILINE | re.IGNORECASE,
)


# The full runtime inventory includes live TCP. A plain --smoke invocation
# must stay offline now that it executes the generated programs.
SMOKE_CASES = (
    "async_provider", "async_capacity", "async_relief", "async_stream",
    "async_child", "async_console", "async_operation", "async_backend",
    "async_file", "async_file_pool", "async_library", "async_worker_error",
    "callback_int64", "retained_callback", "tasks", "task_lifetime",
    "task_failure", "channel_lifetime", "channel_rendezvous",
    "channel_collections", "channel_generic_tokens", "channel_isolates",
    "atomic_blocks", "atomic_channels", "async_package",
)

ASYNC_CASES = {
    "async_provider", "async_capacity", "async_relief", "async_stream", "async_child", "async_console",
    "async_operation", "async_backend", "async_socket", "async_file", "async_file_pool",
    "async_library", "async_worker_error", "async_mixed", "tcp", "tcp_async", "tcp_flow", "callback_int64", "retained_callback",
}

SECONDARY_FINALLY_OOM = "MEO secondary exception in finally: OutOfMemoryException"
SECONDARY_FINALLY_LABELS = {
    "tasks": ("failed finally", "cancelled finally"),
    "task_lifetime": ("waiter cleanup", "self cleanup"),
    "channel_lifetime": ("sender cleanup",),
    "channel_rendezvous": ("old",),
    "async_operation": ("owner cleanup",),
    "async_capacity": ("capacity available",),
    "retained_callback": ("cancelled",),
    "async_library": ("cancelled",),
    "ownership_interactions": ("cancelled",),
}


def secondary_finally_oom(text, expected, labels):
    """A print inside finally can lose its output to the injected allocation."""
    return any(text == expected.replace(label, SECONDARY_FINALLY_OOM)
               for label in labels)


def audit_allocations(name, run_probe, expected):
    # A recovered failure may produce normal output. Count the unperturbed
    # trace first so it cannot terminate either sweep prematurely.
    status, text = run_probe("count")
    match = re.search(r"(?m)^allocation attempts (\d+)$(?:\n)?", text)
    if status or not match or (text[:match.start()] + text[match.end():]).strip("\n") != expected:
        raise RuntimeError(f"Could not measure {name} ({status}): {text}")
    count = int(match[1])
    if not count:
        raise RuntimeError(f"No allocations observed for {name}")
    for mode in ("single", "repeat"):
        for index in range(1, count + 1):
            status, text = run_probe(index, mode)
            if status == 0 and text == expected:
                continue
            if (status in (0, 1) and re.search(
                    r"MEO .*(?:allocation failed|acquisition failed|startup failed|storage failed|"
                    r"OutOfMemoryException|IsolateException|TaskResultCopyException)|^OutOfMemoryException$", text, re.MULTILINE)
                    and not re.search(r"Sanitizer|runtime error:|leak|accounting mismatch", text)):
                continue
            raise RuntimeError(f"{name} {mode} fault {index}/{count} ({status}): {text}")
    status, text = run_probe()
    if status or text != expected:
        raise RuntimeError(f"{name} retry ({status}): {text}")
    print(f"PASS {name}, {count} single and {count} persistent fault positions and retry", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path)
    backend = parser.add_mutually_exclusive_group()
    backend.add_argument("--cc", type=Path)
    backend.add_argument("--clang", type=Path)
    parser.add_argument("--sysroot", type=Path, help="MinGW sysroot for the Windows Clang backend")
    parser.add_argument("--scratch", type=Path)
    parser.add_argument("--test-case", nargs="+")
    parser.add_argument("--async-audit", action="store_true",
                        help="Run counted single and persistent allocation sweeps for asynchronous fixtures")
    parser.add_argument("--smoke", action="store_true",
                        help="Run normal outputs and targeted probes without fault sweeps (default: offline async cases)")
    parser.add_argument("--list", action="store_true")
    args = parser.parse_args()
    if args.list:
        names = [row["Name"] for row in json.loads(CASES.read_text(encoding="utf8"))]
        if args.test_case or args.smoke or args.async_audit:
            parser.error("--list shows the full manifest and takes no execution filters")
        if not names:
            parser.error("empty runtime manifest")
        print(*names, sep="\n")
        return
    if not (args.compiler and args.scratch and (args.cc or args.clang)):
        parser.error("--compiler, --scratch and either --cc or --clang required")
    if args.smoke and args.async_audit:
        parser.error("--smoke and --async-audit are mutually exclusive")
    if args.smoke and not args.test_case:
        args.test_case = SMOKE_CASES
    if args.async_audit:
        if not args.test_case:
            args.test_case = sorted(ASYNC_CASES)
        elif not {name.casefold() for name in args.test_case} <= ASYNC_CASES:
            parser.error("--async-audit requires asynchronous test cases")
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
        backend_env = dict(os.environ, MEO_CLANG=str(clang))
    elif args.clang:
        parser.error("Clang runtime fixtures are supported on Windows and Linux")
    elif args.sysroot:
        parser.error("--sysroot requires Windows --clang")
    elif sys.platform == "win32":
        backend_flags, libraries = ["-Wl,--dynamicbase"], []
    elif sys.platform.startswith("linux") or (sys.platform == "darwin" and args.test_case):
        backend_flags, libraries = ["-std=c99"], ["-lm"]
    elif sys.platform == "darwin":
        parser.error("Select portable runtime fixtures with --test-case on macOS")
    else:
        parser.error("Runtime fixture testing is supported on Windows and Linux")
    compiler = args.compiler.resolve()
    backend = (args.clang or args.cc).resolve()
    scratch_root = args.scratch.resolve()
    scratch_root.mkdir(parents=True, exist_ok=True)
    cases = json.loads(CASES.read_text(encoding="utf-8"))
    names = set()
    for case in cases:
        name = case["Name"].casefold()
        if not name.strip() or name in names:
            parser.error(f"Empty or duplicate runtime case name: {name!r}")
        names.add(name)
    if args.test_case is not None:
        selected = {name.casefold() for name in args.test_case}
        unknown = selected - names
        if unknown:
            parser.error("Unknown test case(s): " + ", ".join(sorted(unknown)))
        cases = [case for case in cases if case["Name"].casefold() in selected]

    for case in cases:
        # Each probe includes program.c by name. Never reuse another case's
        # generated source, headers or asynchronous input files.
        with tempfile.TemporaryDirectory(dir=scratch_root) as directory:
            scratch = Path(directory)
            probe_source = FIXTURES / "memory/allocations/providers/allocation_probe.c"
            name = case["Name"]
            root = SOURCE_ROOTS[case["FixtureRoot"]] if "FixtureRoot" in case else FIXTURES
            files = case["Sources"]
            sources = [root.joinpath(*PureWindowsPath(filename).parts) for filename in files]
            headers = (["--c-header", FIXTURES / "interop/callbacks/providers/callback_int64.h"] if name in ("async_mixed", "async_provider") else
                       ["--c-header", FIXTURES / "language/modules/projects/async_library/main.h"] if name == "ownership_interactions" else
                       ["--c-header", sources[0].with_suffix(".h")]
                       if name in ("async_capacity", "async_relief", "async_stream", "async_library", "async_operation", "async_backend", "async_socket", "retained_callback", "callback_int64",
                                   "atomic_native",
                                   "async_file_pool", "isolate_overlap", "isolate_shutdown",
                                   "task_stack_growth") else
                       ["--c-header", FIXTURES / "memory/allocations/providers/cleanup_markers.h"]
                       if case.get("EmptyBeforeCallocAfter") or case.get("OnlyOwnerBeforeWeakAfter") or
                       name in ("oom_mandatory_cleanup", "oom_recovery", "oom_exception", "oom_payload",
                                   "oom_task", "oom_exhaustion", "isolate_cleanup_budget") else [])
            status, text = run_command([compiler, "--emit-c", *headers, *sources, "program.c"], scratch)
            if status:
                raise RuntimeError(f"MEO compilation failed for {name}: {text}")
            if text:
                print(text, flush=True)

            if name == "async_file":
                for mode, flags in (("native", []), ("blocking", ["-DMEO_FS_BLOCKING_READS"])):
                    reader = scratch / f"file-read-{mode}.exe"
                    subprocess.run([backend, *backend_flags, *flags, FIXTURES / "stdlib/filesystem/providers/file_cancel_probe.c",
                                    "-o", reader, *libraries], cwd=scratch, env=backend_env, check=True)
                    subprocess.run([reader], cwd=scratch, check=True, timeout=30)

            defines = []
            if name in ("builtin_identity", "async_child", "async_provider") and (sys.platform.startswith("linux") or sys.platform == "darwin"):
                defines.append("-DPROCESS_ARGUMENT_PROBE")
            measure_allocations = not args.smoke and (
                args.async_audit or name == "async_file" or case.get("CountAllocations"))
            if measure_allocations:
                defines.append("-DMEO_COUNT_ATTEMPTS")
                if args.async_audit:
                    defines.append("-DMEO_REQUIRE_DENIAL")
            if name == "oom_library":
                defines.extend(["-DMEO_LIBRARY_RUNTIME", "-DMEO_OOM_LIBRARY"])
            if name in ("oom_await_limit", "oom_mandatory_cleanup"):
                defines.append("-DMEO_CHECK_LAST_ALLOCATION")
            if name == "oom_explicit":
                defines.append("-DMEO_CHECK_NO_ALLOCATIONS")
            if name == "pending_return_library":
                defines.extend(["-DMEO_LIBRARY_RUNTIME", "-DMEO_PENDING_RETURN_LIBRARY"])
            if name == "retained_callback":
                defines.extend(["-DMEO_CALLBACK_PROBE", "-DMEO_SHUTDOWN_WARNING_MS=150"])
                shutil.copy(FIXTURES / "interop/events/providers/retained_callback_probe.h", scratch)
            if name in ("tcp", "tcp_async", "tcp_flow", "async_mixed"):
                defines.append("-DMEO_TCP_PROBE")
            if name == "tcp_flow":
                # 8 MiB send and 64 KiB receives must need no payload staging.
                defines.append("-DMEO_IO_BYTES=1")
            if name == "async_socket":
                defines.append("-DMEO_SOCKET_PROBE")
                shutil.copy(ROOT / "runtime" / "socket_pilot.h", scratch)
                shutil.copy(FIXTURES / "stdlib/network/providers/async_socket_probe.h", scratch)
            if name == "async_mixed":
                # The default share of three process slots is two.
                defines.append("-DMEO_IO_REQUESTS=3")
            if name == "async_provider":
                defines.append("-DMEO_SHUTDOWN_WARNING_MS=30")
            if name == "async_capacity":
                defines.extend(["-DMEO_CAPACITY_PROBE", "-DMEO_IO_REQUESTS=4", "-DMEO_IO_BYTES=8"])
            if name in ("async_file", "async_file_pool", "async_mixed", "async_package"):
                (scratch / "async-input.txt").write_bytes(b"hello")
                (scratch / "async-large.txt").write_bytes(b"a" * 4095 + b"\xf0\x9f\x98\x80" + b"z" * 4096)
                (scratch / "async-empty.txt").write_bytes(b"")
                (scratch / "async-bad.txt").write_bytes(b"\xc3")
            if name == "async_relief":
                defines.extend(["-DMEO_RELIEF_PROBE", "-DMEO_IO_RELIEF_MS=10"])
            if name == "async_worker_error":
                defines.append("-DMEO_WORKER_ERROR_PROBE")
            if name == "async_stream":
                # One MiB plus the input fits. Two full copies cannot coexist.
                defines.extend(["-DMEO_PROCESS_HEAP_BYTES=1572864", "-DMEO_STREAM_BYTES=1048577"])
            if name == "async_library":
                defines.extend(["-DMEO_IO_ISOLATE_REQUESTS=4", "-DMEO_IO_ISOLATE_BYTES=128"])
            if name == "async_file_pool":
                defines.extend(["-DMEO_FILE_POOL_PROBE", "-DMEO_FILE_WORKERS=1",
                                "-DMEO_FILE_REQUESTS=2", "-DMEO_FILE_BYTES=8192"])
            if name == "async_backend":
                defines.extend(["-DMEO_SHUTDOWN_WARNING_MS=150", "-DMEO_IO_LIMIT_PROBE",
                                "-DMEO_IO_REQUESTS=4", "-DMEO_IO_BYTES=8", "-DMEO_IO_WORKERS=1",
                                "-DMEO_IO_ISOLATE_REQUESTS=2", "-DMEO_IO_ISOLATE_BYTES=4"])
            if name in ("async_operation", "async_backend"):
                defines.append(f"-D{name.upper()}_PROBE")
                shutil.copy(input_path(f'{name}_probe.h'), scratch)
            if name == "task_stack_growth":
                defines.append("-DSTACK_GROWTH_PROBE")
            if "Workers" in case:
                defines.extend(["-DISOLATE_PROBE", f"-DMEO_WORKERS={case['Workers']}"])
                if name == "isolate_overlap":
                    defines.append("-DISOLATE_OVERLAP")
                if name == "isolate_limit":
                    defines.append("-DMEO_ISOLATE_LIMIT=2")
                if name == "isolate_shutdown":
                    defines.extend(["-DISOLATE_SHUTDOWN", "-DMEO_SHUTDOWN_WARNING_MS=10"])
                if name == "isolate_heap":
                    defines.append("-DMEO_ISOLATE_HEAP_BYTES=65536")
            if case.get("CollectionCleanupProbe"):
                defines.append("-DCOLLECTION_CLEANUP_PROBE")
            if case.get("CollectionReplacementProbe"):
                shutil.copyfile(FIXTURES / "language/collections/providers/collection_replacement_probe.h",
                                scratch / "collection_replacement_probe.h")
                defines.append("-DCOLLECTION_REPLACEMENT_PROBE")
            if case.get("RuntimeValidation"):
                defines.append("-DMEO_RUNTIME_VALIDATE")
            if "TaskStackBudgetMiB" in case:
                defines.append(f"-DMEO_TASK_STACK_BUDGET_MIB={case['TaskStackBudgetMiB']}")
            if "TaskStackMaxKiB" in case:
                defines.append(f"-DMEO_TASK_STACK_MAX_KIB={case['TaskStackMaxKiB']}")
            if "TaskStackChargeKiB" in case:
                defines.append(f"-DMEO_TASK_STACK_CHARGE_KIB={case['TaskStackChargeKiB']}")
            if "ProcessStackChargeKiB" in case:
                defines.append(f"-DMEO_PROCESS_STACK_CHARGE_KIB={case['ProcessStackChargeKiB']}")
            if headers and headers[-1].name == "cleanup_markers.h":
                defines.append("-DMEO_CLEANUP_MARKERS")
            if case.get("EmptyBeforeCallocAfter"):
                defines.append(f"-DEXPECT_EMPTY_BEFORE_CALLOC_AFTER={case['EmptyBeforeCallocAfter']}")
            if case.get("OnlyOwnerBeforeWeakAfter"):
                defines.append(f"-DEXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER={case['OnlyOwnerBeforeWeakAfter']}")
            probe = scratch / f"probe-{name}.exe"
            extra = ["-lws2_32"] if (name == "async_socket" or "-DMEO_TCP_PROBE" in defines) and sys.platform == "win32" else []
            if name in ("callback_int64", "async_mixed", "async_provider"):
                extra.append(FIXTURES / "interop/callbacks/providers/callback_int64_provider.c")
            if name in ("async_library", "ownership_interactions"):
                extra.append(FIXTURES / "stdlib/packages/providers/async_library_provider.c")
            if name == "async_stream":
                extra.append(FIXTURES / "language/modules/projects/async_stream/provider.c")
            if name == "atomic_native":
                extra.append(FIXTURES / "interop/providers/native/atomic_native_provider.c")
            status, text = run_command([backend, *backend_flags, *defines, "-o", probe, "-I", scratch, probe_source, *libraries, *extra],
                                       scratch, backend_env)
            if status:
                raise RuntimeError(f"Allocation probe build failed for {name}: {text}")
            if text:
                print(text, flush=True)
            probe_env = os.environ.copy()
            if name in ("async_child", "async_provider"):
                probe_env["PATH"] = str(scratch) + os.pathsep + probe_env.get("PATH", "")
            probe_env.pop("MEO_STACK_TRACE_LIMIT", None)
            probe_env.pop("MEO_AWAIT_TRACE_LIMIT", None)
            probe_env.pop("MEO_EMERGENCY_AWAIT_LIMIT", None)
            probe_env.pop("MEO_CLEANUP_BUDGET", None)
            if "CleanupBudget" in case:
                probe_env["MEO_CLEANUP_BUDGET"] = str(case["CleanupBudget"])

            def run_probe(*arguments):
                if "Workers" not in case:
                    return run_command([probe, *arguments], scratch, probe_env)
                result = subprocess.run([probe, *map(str, arguments)], cwd=scratch,
                                        input="x" * 4095 + "\nbad\u0000line\n" if name == "async_console" else None,
                                        stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                        text=True, timeout=15, env=probe_env)
                return result.returncode, result.stdout.rstrip("\r\n")

            status, text = run_probe(*case.get("AllocationFault", []))
            expected = case["Output"].replace("{source}", sources[0].as_posix())
            if case.get("Unordered"):
                actual_lines = sorted(text.split("\n"), key=str.casefold)
                expected_lines = sorted(expected.split("\n"), key=str.casefold)
                matches = actual_lines == expected_lines
            else:
                matches = text == expected
            if status != case["Status"] or not matches:
                raise RuntimeError(f"Unexpected status or output for {probe} ({status}): {text}")
            if status == case["Status"] and secondary_finally_oom(
                    text, expected, SECONDARY_FINALLY_LABELS.get(name, ())):
                continue

            if name == "async_operation":
                for move in ("local", "field"):
                    probe_env["MEO_PROBE_BUSY_MOVE"] = move
                    rejected, message = run_probe()
                    del probe_env["MEO_PROBE_BUSY_MOVE"]
                    if rejected != 1 or message != "MEO native resource has pending operations":
                        raise RuntimeError(f"Unexpected busy {move} move ({rejected}): {message}")

            if name == "retained_callback":
                probe_env["MEO_PROBE_DELAY_CALLBACK"] = "1"
                delayed, output = run_probe()
                del probe_env["MEO_PROBE_DELAY_CALLBACK"]
                warning = (r"(?m)^MEO still waiting for native callback unregistration "
                           r"\(pending: 1, retained queue bytes: [1-9][0-9]*\)\n")
                remaining, count = re.subn(warning, "", output)
                if delayed or count != 1 or remaining != expected:
                    raise RuntimeError(f"Unexpected delayed callback acknowledgement ({delayed}): {output}")

            if name == "async_relief":
                probe_env["MEO_DENY_RELIEF"] = "1"
                denied, output = run_probe()
                del probe_env["MEO_DENY_RELIEF"]
                if denied or output != expected:
                    raise RuntimeError(f"Unexpected reserve worker failure ({denied}): {output}")

            if name == "async_backend":
                probe_env["MEO_PROBE_SKIP_WORK"] = "1"
                skipped, output = run_probe()
                del probe_env["MEO_PROBE_SKIP_WORK"]
                if skipped or output != expected:
                    raise RuntimeError(f"Unexpected cancellation before native entry ({skipped}): {output}")
                probe_env["MEO_PROBE_DELAY_ACK"] = "1"
                delayed, output = run_probe()
                del probe_env["MEO_PROBE_DELAY_ACK"]
                lines = output.splitlines()
                warning = r"MEO readiness backend #2 operation #\d+ age (\d+) ms: awaiting acknowledgement"
                shutdown = (r"MEO shutdown (?:stop|join/drain|acknowledgement) backend #2 "
                            r"provider #\d+ age \d+ ms pending 1 bytes 0")
                ages = [int(m[1]) for line in lines if (m := re.fullmatch(warning, line))]
                stage_lines = [line for line in lines if re.fullmatch(shutdown, line)]
                if (delayed or len(ages) != 1 or ages[0] < 150 or len(stage_lines) > 1 or
                        len(lines) != 4 + len(stage_lines) or expected not in lines or
                        "MEO still waiting for asynchronous backend shutdown" not in lines or
                        "MEO outstanding asynchronous operations: 1" not in lines):
                    raise RuntimeError(f"Unexpected delayed acknowledgement ({delayed}): {output}")

            if name == "oom_await_limit":
                source = sources[0].as_posix()
                sites = [("<async>", n) for n in range(6, 23, 2)] + [("<async>", 25), ("main", 30)]
                probe_env["MEO_AWAIT_TRACE_LIMIT"] = "0"
                for limit in (0, 2, 8, 9, 10, 11, 64):
                    probe_env["MEO_EMERGENCY_AWAIT_LIMIT"] = str(limit)
                    # Reserving overflow storage adds one allocation before the task fails.
                    status, text = run_probe(45 + int(limit > 8), "repeat")
                    lines = ["MEO object allocation failed"]
                    lines.extend(f"  awaited by {fn} ({source}:{line})" for fn, line in sites[:limit])
                    if 0 < limit < len(sites):
                        lines.append("  ... later awaits omitted")
                    if status != 1 or text.splitlines() != lines:
                        raise RuntimeError(f"Emergency await limit {limit} ({status}): {text}")
                status, text = run_probe(1, "repeat")
                if status != 1 or text != "MEO emergency await storage allocation failed":
                    raise RuntimeError(f"Emergency reserve failure ({status}): {text}")

            if name in ("trace_limit", "trace_await_limit"):
                # Run the same binary with different startup limits.
                source = sources[0].as_posix()
                for frames, awaits in ((0, 0), (0, 2), (1, 0), (2, 1), (33, 9),
                                       (42, 10), (42, 11), (4294967295, 4294967295)):
                    probe_env.update(MEO_STACK_TRACE_LIMIT=str(frames), MEO_AWAIT_TRACE_LIMIT=str(awaits))
                    lines = [f"MEO uncaught exception 'Failure' at {source}:4"]
                    if name == "trace_limit":
                        stack = [("recurse", 4)] + [("recurse", 5)] * 40 + [("main", 8)]
                        history = []
                    else:
                        stack = [("<async>", 4)]
                        history = [("<async>", n) for n in range(6, 23, 2)] + [("<async>", 25), ("main", 29)]
                    for label, entries, count, omitted in (
                            ("at", stack, frames, "older frames"),
                            ("awaited by", history, awaits, "later awaits")):
                        lines.extend(f"  {label} {fn} ({source}:{line})" for fn, line in entries[:count])
                        if 0 < count < len(entries):
                            lines.append(f"  ... {omitted} omitted")
                    status, text = run_probe()
                    if status != 1 or text.splitlines() != lines:
                        raise RuntimeError(f"{name} limits {frames}/{awaits} ({status}): {text}")
                if name == "trace_await_limit":
                    # The last run kept all eleven sites. Fail the ninth and
                    # tenth deliveries, then the second observation of the last.
                    for fault, kept in ((47, 8), (48, 9), (51, 10)):
                        status, text = run_probe(fault)
                        shortened = lines[:2 + kept] + ["  ... later awaits omitted"]
                        if status != 1 or text.splitlines() != shortened:
                            raise RuntimeError(f"Await trace allocation {fault} ({status}): {text}")
                for key in ("MEO_STACK_TRACE_LIMIT", "MEO_AWAIT_TRACE_LIMIT", "MEO_EMERGENCY_AWAIT_LIMIT"):
                    for invalid in ("-1", "12x", "4294967296"):
                        probe_env[key] = invalid
                        status, text = run_probe()
                        if status != 1 or text != f"{key} must be a decimal integer from 0 to 4294967295":
                            raise RuntimeError(f"Unexpected {key}={invalid} result ({status}): {text}")
                    probe_env.pop(key)

            # Smoke still executes the allocation probe and checks the lifecycle
            # controls above. Only the allocation-failure sweeps are optional.
            if args.smoke:
                print(f"PASS {name} runtime probe", flush=True)
                continue
            if measure_allocations:
                audit_allocations(name, run_probe, expected)
                continue
            if case.get("SweepFaults", case["Status"] == 0 and "Workers" not in case and "AllocationFault" not in case):
                limit = case.get("AllocationLimit", 512)
                copy_failure_seen = False
                for failure in range(1, limit + 1):
                    status, text = run_probe(failure)
                    if status == case["Status"] and secondary_finally_oom(
                            text, expected, SECONDARY_FINALLY_LABELS.get(name, ())):
                        continue
                    # Failed child isolates expose IsolateException to the parent.
                    if (name in ("retained_callback", "async_socket", "channel_collections")
                            and status == 1 and re.fullmatch(
                                r"MEO uncaught exception 'IsolateException' at (" +
                                re.escape(sources[0].as_posix()) + r":\d+)\n  at main \(\1\)", text)):
                        continue
                    if name == "channel_collections" and status == 0:
                        diagnostic = "MEO unobserved task exception 'OutOfMemoryException' at <runtime>:0"
                        if sorted(text.splitlines()) == sorted([*expected.splitlines(), diagnostic]):
                            continue
                    if name in ("retained_callback", "callback_int64"):
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.search(
                                r"^MEO (callback allocation|operation allocation|worker pool allocation|string allocation|"
                                r"object allocation|task allocation|native buffer allocation|weak handle acquisition|isolate startup|"
                                r"exception storage) failed$", text, re.MULTILINE):
                            continue
                        raise RuntimeError(f"Unexpected callback fault {failure} ({status}): {text}")
                    if name in ("tcp", "tcp_async"):
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.search(
                                r"^MEO (operation allocation|worker pool allocation|string allocation|"
                                r"task allocation|object allocation|weak handle acquisition|native buffer allocation|exception storage) failed$",
                                text, re.MULTILINE):
                            continue
                        # If the sender fails before connecting, accept times out
                        # before the parent reaches await. Both failures must surface.
                        if (name == "tcp_async" and status == 1 and
                                "MEO unobserved task exception 'OutOfMemoryException' at <runtime>:0" in text and
                                re.search(r"^MEO uncaught exception 'NetworkError' at .+:25$", text, re.MULTILINE)):
                            continue
                        raise RuntimeError(f"Unexpected TCP fault {failure} ({status}): {text}")
                    if name == "async_socket":
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.fullmatch(
                                r"MEO (operation allocation|worker pool allocation|isolate startup|"
                                r"task allocation|object allocation|weak handle acquisition|native buffer allocation) failed"
                                r"(?:\n  awaited by main \(" + re.escape(sources[0].as_posix()) +
                                r":\d+\))?", text):
                            continue
                        raise RuntimeError(f"Unexpected socket fault {failure} ({status}): {text}")
                    if name in ("async_library", "ownership_interactions"):
                        # The final print can itself fail during cancellation.
                        if (status == 0 and text == expected.replace(
                                "cancelled", "MEO secondary exception in finally: OutOfMemoryException")):
                            continue
                        if status == 0 and text == expected.replace("cancelled", "OutOfMemoryException\ncancelled"):
                            continue
                        if status == 0 and text == expected:
                            break
                        if status == 1 and re.search(
                                r"^MEO (?:(?:(?:embedded )?object|operation|worker pool|buffer|native buffer|task|string) allocation|"
                                r"weak handle acquisition|exception storage) failed$", text, re.MULTILINE):
                            continue
                        raise RuntimeError(f"Unexpected library fault {failure} ({status}): {text}")
                    if name in ("async_operation", "async_backend"):
                        if status == 0 and text == expected:
                            break
                        # A failed admission inside clock propagates at its await.
                        source = re.escape(sources[0].as_posix())
                        if name == "async_operation" and status == 1 and re.fullmatch(
                                r"MEO (?:(?:object|task|operation) allocation|weak handle acquisition) failed"
                                rf"(?:\n  awaited by [^\n]+ \({source}:\d+\))?"
                                rf"\n  awaited by checkScheduler \({source}:\d+\)", text):
                            continue
                        if status == 1 and re.fullmatch(
                                r"MEO operation allocation failed\n"
                                rf"MEO uncaught exception 'IsolateException' at {source}:(\d+)\n"
                                rf"  at main \({source}:\1\)", text):
                            continue
                        if status == 1 and re.fullmatch(
                                r"MEO (operation allocation|worker pool allocation|isolate startup|"
                                r"task allocation|object allocation|string allocation|native buffer allocation|"
                                r"exception storage|weak handle acquisition) failed"
                                r"(?:\nowner cleanup)?", text):
                            continue
                        raise RuntimeError(f"Unexpected operation fault {failure} ({status}): {text}")
                    if name.startswith("channel") and status == 1 and re.search(
                            r"^MEO (channel allocation|worker pool allocation|isolate startup) failed$", text, re.MULTILINE):
                        continue
                    if name == "isolate_fault" and status == 1 and re.fullmatch(
                            r"MEO (?:worker pool allocation failed|isolate startup failed|"
                            r"(?:string allocation failed\n)?uncaught exception "
                            r"(?:'IsolateException' at (.+:\d+)\n  at main \(\1\)|"
                            r"'TaskResultCopyException' at .+:\d+))", text):
                        continue
                    if name in ("tasks", "task_lifetime") and status == 1 and re.search(
                            r"^MEO uncaught exception 'TaskResultCopyException' at .+:\d+$", text, re.MULTILINE):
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
                    if name == "iterator_fatal" and status == 1:
                        # Either finally print can allocate while the original fatal unwinds.
                        secondary = "MEO secondary exception in finally: OutOfMemoryException"
                        if any(sorted(text.splitlines()) == sorted(expected.replace(label, secondary).splitlines())
                               for label in ("current", "outer")):
                            continue
                    if case.get("SweepFaults") and status == case["Status"] and text == expected:
                        break
                    if (name in ("pending_return_fatal_text", "pending_return_fatal_struct")
                            and status == 1 and text == "MEO integer arithmetic error\n"
                            "MEO exception superseded by fatal failure: OutOfMemoryException"):
                        continue
                    if status != 1 or not ALLOCATION_FAILURE.search(text):
                        raise RuntimeError(f"Unexpected result injecting allocation failure {failure} into {name}: {text}")
                else:
                    raise RuntimeError(f"Allocation sweep exceeded its limit for {name}")
                if case.get("NoAllocations") and failure != 1:
                    raise RuntimeError(f"Unexpected allocation in {name}")
                print(f"PASS {name}, including {failure - 1} allocation failures", flush=True)
            else:
                print(f"PASS {name}", flush=True)


if __name__ == "__main__":
    main()
