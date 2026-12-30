"""Phase 28B. Bounded offline contention, ownership and scaling checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time

from tests.concurrency.tasks.scheduler import FIX, HARNESS, ROOT, run, toolchain


def verify(p, soak=False):
    if soak:
        samples = re.findall(r"^sample (\d+) (\d+)$", p.stderr, re.M)
        if (p.stdout.strip() != "done 5120" or len(samples) != 20 or
                len(set(samples[1:])) != 1 or samples[1] == ("0", "0")):
            raise RuntimeError(p)
        print("PASS 20 batches, steady live blocks and bytes", *samples[-1], flush=True)
    else:
        match = re.fullmatch(r"(\d+ \d+ \d+ \d+)\ndone 256\n?", p.stdout)
        if not match or min(map(int, match[1].split())) < 1:
            raise RuntimeError(p)
        print("PASS progress, FIFO, cancellation and file data, gaps", match[1], flush=True)


def project(root, c):
    run(root, c, "create", "cli", "hardening")
    app = root / "hardening"
    src = app / "src/hardening/main.meo"
    shutil.copyfile(FIX / "concurrency/tasks/contention/main.meo", src)
    run(app, c, "build")
    verify(run(app, c, "run", "--", "test", timeout=60))
    run(app, c, "build", "--debug")
    verify(run(app, app / "build/debug" / ("hardening" + c.suffix), "test", timeout=30))

    # Only the disposable diagnostic copy calls the native ledger.
    (root / "sample.h").write_text("void sample_live(void);\n", encoding="ascii")
    tracked = src.read_text(encoding="utf-8").replace(
        "exception Failed", 'extern "C" void sample_live();\nexception Failed').replace(
        "// SAMPLE", "unsafe { sample_live(); }")
    (app / "probe.meo").write_text(tracked, encoding="utf-8")
    (root / "sample.c").write_text(
        '#include "allocation_probe.c"\n'
        'void sample_live(void) {\n'
        '    ledger_lock();\n'
        '    fprintf(stderr, "sample %zu %zu\\n", live_count, live_bytes);\n'
        '    ledger_unlock();\n'
        '}\n', encoding="ascii")
    run(root, c, "--emit-c", "--c-header", root / "sample.h", app / "probe.meo", "program.c")
    probe = root / ("tracked" + c.suffix)
    for workers in (1, 2, 4):
        run(root, *toolchain(c), "-I", FIX / "memory/allocations/providers", "-I", root, "-I", c.parent / "stdlib",
            "-DISOLATE_PROBE", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
            "-DPROCESS_ARGUMENT_PROBE", "-DMEO_AUTHOR_PROBE", f"-DMEO_WORKERS={workers}",
            "sample.c", "-lm", "-o", probe)
        for mode in ("test", "soak"):
            p = run(app, probe, mode, timeout=90)
            peak = re.search(r"^peak (\d+) final 0$", p.stderr, re.M)
            if not peak:
                raise RuntimeError(p)
            print(f"workers={workers} mode={mode} peak={peak[1]} final=0", flush=True)
            verify(p, mode == "soak")
    if any((app / path).exists() for path in ("a.txt", "b.txt", "c.txt", "d.txt")):
        raise RuntimeError("leftover data file")


def runtime(root, c):
    flags = ["--cc" if sys.platform == "darwin" else "--clang",
             c.parent / "llvm/bin/clang.exe" if sys.platform == "win32" else "/usr/bin/clang"]
    if sys.platform == "win32":
        flags += ["--sysroot", c.parent / "mingw"]
    for option, cases in (
        ("--smoke", "task_cycle scheduler_turns scheduler_two isolate_cancel isolate_shutdown "
                    "isolate_overlap task_failure channel_cancel channel_rendezvous channel_lifetime"),
        ("--async-audit", "async_operation async_backend async_file async_stream"),
    ):
        subprocess.run([sys.executable, "-B", HARNESS, "--compiler", c, *flags, "--scratch", root,
                        option, "--test-case", *cases.split()], cwd=ROOT, check=True, timeout=600)


def faults(root, c):
    probe = root / ("denied" + c.suffix)
    env = {k: v for k, v in os.environ.items() if k not in ("MEO_DENY", "MEO_REPEAT")}
    for source, args, output in (
        (FIX / "concurrency/tasks/contention/copies.meo", [], "worker payload copied"),
        (ROOT / "examples/concurrency/src/concurrency/main.meo", ["files"], "files ok"),
    ):
        run(root, c, "--emit-c", source, "program.c")
        run(root, *toolchain(c), "-I", root, "-I", c.parent / "stdlib", "-DISOLATE_PROBE",
            "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DPROCESS_ARGUMENT_PROBE",
            "-DMEO_AUTHOR_PROBE", "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_DENIAL",
            "-DMEO_WORKERS=2", FIX / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", probe)

        def clean():
            p = run(root, probe, *args, env=env, timeout=15)
            if p.stdout.strip() != output or not re.search(r"^peak \d+ final 0$", p.stderr, re.M):
                raise RuntimeError(p)
            return int(re.search(r"allocation attempts (\d+)", p.stderr)[1])

        count = clean()
        if not 0 < count <= 512:
            raise RuntimeError((source, count))
        for site in range(1, count + 1):
            for mode in ("once", "repeat"):
                p = run(root, probe, *args, timeout=15, status=1,
                        env=dict(env, MEO_DENY=str(site), MEO_REPEAT=mode))
                if (p.stdout or f"denied allocation {site}" not in p.stderr.splitlines() or
                        not re.search(r"^peak \d+ final 0$", p.stderr, re.M) or
                        not re.search(r"allocation failed|exception storage failed|weak handle acquisition failed|"
                                      r"isolate startup failed|OutOfMemoryException|IsolateException|"
                                      r"TaskResultCopyException", p.stderr)):
                    raise RuntimeError((source, site, mode, p))
        clean()
        print(f"PASS {source.name} {count} single and persistent denials, zero live bytes and retry", flush=True)


def scaling(root, c):
    # Same generated code, no instrumentation or sanitizers in the timing runs.
    run(root, c, "--emit-c", FIX / "concurrency/tasks/contention/scaling.meo", "program.c")
    expected = str(sum((i * 19 + 3) % 997 for i in range(1_000_000)))
    clang = toolchain(c) if sys.platform == "win32" else ["/usr/bin/clang"]
    variants = [("default", "program.c")]
    if sys.platform.startswith("linux"):
        variants.append(("thread-clock-control", FIX / "concurrency/tasks/contention/thread_clock.c"))
    exe = root / ("compute" + c.suffix)
    for label, source in variants:
        for workers in (1, 2, 4):
            run(root, *clang, "-I", root, "-I", c.parent / "stdlib", "-O2",
                f"-DMEO_WORKERS={workers}", source, "-lm", "-o", exe)
            samples = {mode: [] for mode in ("serial", "two", "four")}
            for trial in range(6):
                for mode in (reversed(samples) if trial % 2 else samples):
                    start = time.perf_counter_ns()
                    p = run(root, exe, mode, timeout=15)
                    elapsed = (time.perf_counter_ns() - start) / 1e6
                    if p.stderr or p.stdout.strip() != expected:
                        raise RuntimeError(p)
                    if trial:
                        samples[mode].append(round(elapsed, 3))
            print(label, workers, "ms serial/two/four", *(median(v) for v in samples.values()),
                  samples, flush=True)
    if sys.platform.startswith("linux"):
        run(root, *clang, "-I", root, "-I", c.parent / "stdlib", "-O2", "-DMEO_WORKERS=2",
            FIX / "concurrency/tasks/contention/scheduler_cost.c", "-lm", "-o", exe)
        print("Linux calls/ms lock unlock broadcast clock, context switches", flush=True)
        for mode in ("serial", "two", "four"):
            p = run(root, exe, mode, timeout=15)
            rows = [line.split() for line in p.stderr.splitlines()]
            if (p.stdout.strip() != expected or len(rows) != (1 if mode == "serial" else 3)
                    or any(len(row) != 7 or row[0] != "thread" for row in rows)):
                raise RuntimeError(p)
            # The compute-only workers notify the parent on completion.
            # Requeuing runnable work locally must not wake the pool per turn.
            wakes = sum(int(row[4].split("/")[0]) for row in rows)
            switches = sum(int(row[6]) for row in rows)
            if wakes > 16 or switches < 1000:
                raise RuntimeError((mode, wakes, switches))
            print(mode, p.stderr.strip(), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--stress", required=True, action="store_true", help="explicitly enable bounded checks")
    parser.add_argument("--only", choices=["project", "runtime", "faults", "scaling"])
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-hardening-") as folder:
        for test in (project, runtime, faults, scaling):
            if args.only in (None, test.__name__):
                test(Path(folder).resolve(), args.compiler.resolve(strict=True))
