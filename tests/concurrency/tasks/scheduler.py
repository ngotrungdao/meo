"""Phase 28 project, scheduler, ownership and bounded measurement checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from threading import Timer

from meow.tests.integration.graphics.sdl import toolchain
from meow.tests.integration.database.database_profile import measure

ROOT = TESTS.parent
FIX = ROOT / "tests"
HARNESS = TESTS / "runtime/cases/run_runtime_cases.py"


def run(cwd, *command, env=None, status=0, timeout=120):
    p = subprocess.run(command, cwd=cwd, capture_output=True, text=True, env=env, timeout=timeout)
    if p.returncode != status or re.search("ALARM|Sanitizer|runtime error:|accounting mismatch|live allocation at exit", p.stderr):
        raise RuntimeError((command, p.returncode, p.stdout, p.stderr[:2500]))
    return p


def sample_io(app, exe):
    # Wall-clock boundaries observable by a parent. Both markers include pipe delivery.
    start = time.perf_counter_ns()
    with tempfile.TemporaryFile() as err, subprocess.Popen(
            [exe, "sample"], cwd=app, stdout=subprocess.PIPE, stderr=err) as child:
        timer = Timer(15, child.kill)
        timer.start()
        try:
            ready = child.stdout.readline().strip()
            opened = time.perf_counter_ns()
            result = child.stdout.readline().strip()
            finished = time.perf_counter_ns()
            status = child.wait()
            end = time.perf_counter_ns()
        finally:
            timer.cancel()
            timer.join()
        err.seek(0)
        errors = err.read()
        if status or errors or ready != b"ready" or result != b"files ok" or child.stdout.read():
            raise RuntimeError((status, errors, ready, result))
    print("ms launch file-work exit", *(round(t / 1e6, 3) for t in
          (opened - start, finished - opened, end - finished)), flush=True)


def project(root, c):
    run(root, c, "create", "cli", "concurrency")
    app = root / "concurrency"
    src = Path("src/concurrency/main.meo")
    shutil.copyfile(ROOT / "examples/concurrency" / src, app / src)
    run(app, c, "check")
    run(app, c, "build")
    exe = app / "build" / (app.name + c.suffix)
    for mode, expected in [("pipeline", "completed 64"), ("files", "files ok"), ("pipes", "pipes ok")]:
        args = [mode, str(exe)] if mode == "pipes" else [mode]
        p = run(app, c, "run", "--", *args)
        # macOS 26 SDKs warn during the CLI rebuild about the legacy spawn action.
        if p.stderr and not (sys.platform == "darwin" and
                             "warning: 'posix_spawn_file_actions_addchdir_np' is deprecated" in p.stderr and
                             p.stderr.strip().endswith("1 warning generated.") and
                             "MEO " not in p.stderr):
            raise RuntimeError((mode, p))
        if p.stdout.strip() != expected or (app / "result.txt").exists():
            raise RuntimeError((mode, p))
    print("PASS pipeline, cancellation-safe owners, file and child I/O", flush=True)
    run(app, c, "build", "--debug")
    debug = app / "build/debug" / exe.name
    if run(app, debug, "pipeline", timeout=15).stdout.strip() != "completed 64":
        raise RuntimeError("debug pipeline")
    for mode in ("empty", "measure"):
        measure(app, c, [mode], [], None)
    for _ in range(3):
        sample_io(app, exe)
        start = time.perf_counter_ns()
        p = run(app, exe, "measure", timeout=15)
        if p.stderr or not re.fullmatch(r"\d+( \d+){5}", p.stdout.strip()):
            raise RuntimeError(p)
        print("ms launch+exit inclusive", round((time.perf_counter_ns()-start)/1e6, 3),
              "create yield channel serial parallel cancel", p.stdout.strip(), flush=True)
    run(app, c, "--emit-c", app / src, "program.c")
    probe = app / ("tracked" + c.suffix)
    run(app, *toolchain(c), "-I", app, "-I", c.parent / "stdlib", "-DISOLATE_PROBE",
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DPROCESS_ARGUMENT_PROBE",
        "-DMEO_AUTHOR_PROBE", "-DMEO_COUNT_ATTEMPTS", FIX / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", probe)
    for mode in ("files", "pipeline", "measure"):
        p = run(app, probe, mode, timeout=30)
        if not re.search(r"peak \d+ final 0", p.stderr):
            raise RuntimeError(p)
        print("PASS tracked", mode, p.stderr.strip(), flush=True)
    # Include task setup and worker staging. Never write to a user path.
    for site in range(1, 21):
        for repeat in ("once", "repeat"):
            p = run(app, probe, "files", status=1, env=dict(os.environ, MEO_DENY=str(site), MEO_REPEAT=repeat))
            if not re.search(r"peak \d+ final 0", p.stderr) or not re.search(r"allocation failed|exception storage failed|weak handle acquisition failed|OutOfMemoryException", p.stderr):
                raise RuntimeError(p)
    retry = run(app, probe, "files")
    if retry.stdout.strip() != "files ok" or not re.search(r"peak \d+ final 0", retry.stderr):
        raise RuntimeError(retry)
    print("PASS 40 injected allocation failures and retry", flush=True)


def runtime(root, c, cc):
    flags = ["--cc" if sys.platform == "darwin" else "--clang", cc]
    if sys.platform == "win32":
        flags += ["--sysroot", c.parent / "mingw"]
    subprocess.run([sys.executable, "-B", HARNESS, "--compiler", c, *flags, "--scratch", root,
                    "--smoke", "--test-case", "scheduler_turns", "scheduler_two", "task_cycle",
                    "isolates", "isolate_overlap", "isolate_cancel", "isolate_shutdown", "task_failure",
                    "channel_cancel", "async_operation", "async_backend"], cwd=ROOT, check=True)


def handoff(root, c):
    if sys.platform not in ("linux", "darwin"):
        raise RuntimeError("socket experiment restricted to authorized POSIX hosts")
    folder = FIX / "concurrency/tasks/scheduler"
    run(root, c, "--emit-c", "--c-header", folder / "handoff.h", folder / "handoff.meo", "program.c")
    exe = root / "handoff"
    run(root, *toolchain(c), "-I", root, "-I", FIX, "-I", c.parent / "stdlib", "-DISOLATE_PROBE",
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", folder / "handoff.c", "-lm", "-o", exe)
    for mode in ("normal", "before", "park", "deadline", "early", "child_oom", "deny_handle", "deny_environment",
                 "deny_task", "deny_result", "normal"):
        denied = mode.startswith("deny")
        p = run(root, exe, env=dict(os.environ, MEO_HANDOFF=mode), status=int(denied or mode == "child_oom"), timeout=12)
        moved = int(not denied)
        entered = int(not denied and mode != "before")
        parked = int(mode in ("park", "deadline", "early", "child_oom"))
        ledger = f"move {moved} entry {entered} close 1 armed {parked} disarmed {parked}"
        if ledger not in p.stderr or not re.search(r"peak \d+ final 0", p.stderr) or (
                (denied or mode == "child_oom") and "allocation failed" not in p.stderr):
            raise RuntimeError((mode, p))
        print("PASS handoff", mode, ledger, "final 0", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--only", choices=("runtime", "project", "handoff"))
    parser.add_argument("--loopback", action="store_true")
    args = parser.parse_args()
    if args.only == "handoff" and not args.loopback:
        parser.error("the socket experiment needs explicit loopback permission")
    with tempfile.TemporaryDirectory(prefix="meo28-") as tmp:
        c = args.compiler.resolve()
        if args.only in (None, "runtime"):
            runtime(Path(tmp), c, args.cc.resolve())
        if args.only in (None, "project"):
            project(Path(tmp), c)
        if args.loopback and args.only in (None, "handoff"):
            handoff(Path(tmp), c)
