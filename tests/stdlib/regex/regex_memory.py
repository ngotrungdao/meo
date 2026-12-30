"""Bounded std.regex cost comparison and per-allocation cleanup sweep."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import statistics
import subprocess
import tempfile
import time
from types import SimpleNamespace

from tests.interop.bindings.native_author_tests import require
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.bindings.native_generation_tests import run


HERE = TESTS / "stdlib/regex/regex"
LEDGER = TESTS / "memory/allocations/providers/allocation_probe.c"


def instrument(build, name, sanitize):
    run(build.compiler, "--emit-c", HERE / (name + ".meo"), build.root / "program.c",
        cwd=build.root)
    exe, env = compile_probe(build, name + "-ledger", LEDGER, build.compiler.parent / "stdlib",
                             sanitize, "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                             "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC",
                             "-DPROCESS_ARGUMENT_PROBE")

    def execute(*args):
        p = subprocess.run([exe, *args], cwd=build.root, env=env, text=True,
                           capture_output=True, timeout=20)
        # The ledger also checks live blocks and balanced allocation/free
        # counts, failing with status 98 even for a zero-byte allocation.
        require(re.search(r"^peak \d+ final 0$", p.stderr, re.M)
                and "Sanitizer" not in p.stderr and "runtime error:" not in p.stderr
                and "runtime invariant failed" not in p.stderr, p)
        return p
    return execute


def measured(probe, expected):
    p = probe("count")
    require(p.returncode == 0 and p.stdout.strip() == expected, p)
    calls = re.search(r"^allocation attempts (\d+)$", p.stderr, re.M)
    peak = re.search(r"^peak (\d+) final 0$", p.stderr, re.M)
    require(calls and int(calls[1]) > 0 and peak and int(peak[1]) > 0, p)
    return int(calls[1]), int(peak[1])


def profile(build, name, sanitize):
    # Time ordinary installed project executables separately from the
    # allocation probes. Include process startup and one-time setup.
    root, compiler = build.root, build.compiler
    run(compiler, "create", "cli", name, cwd=root)
    app = root / name
    source = (HERE / (name + ".meo")).read_text(encoding="utf8")
    (app / "src" / name / "main.meo").write_text(f"module {name};\n" + source, encoding="utf8")
    run(compiler, "build", cwd=app)
    expected = str(32 * (4 + 3 + 5 + 1))
    require(run(compiler, "run", cwd=app) == expected, name + " project output")
    exe = app / "build" / (name + compiler.suffix)
    samples = []
    for _ in range(3):
        started = time.perf_counter_ns()
        p = subprocess.run([exe], cwd=app, text=True, capture_output=True, timeout=20)
        samples.append((time.perf_counter_ns() - started) / 1e6)
        require(p.returncode == 0 and p.stdout.strip() == expected, p)
    calls, peak = measured(instrument(build, name, sanitize), expected)
    print(f"{name} iterations=32 output={expected} median_ms={statistics.median(samples):.3f}"
          f" exe_bytes={exe.stat().st_size} attempts={calls} peak_bytes={peak} final=0", flush=True)


def growth(build, sanitize):
    probe = instrument(build, "scale", sanitize)
    previous = None
    for size in (64, 128, 256):
        p = probe("count", "a" * size)
        require(p.returncode == 0, p)
        n, visits, classes, work = map(int, p.stdout.split())
        require(n == size and visits > 0 and classes > 0, p)
        calls = int(re.search(r"^allocation attempts (\d+)$", p.stderr, re.M)[1])
        peak = int(re.search(r"^peak (\d+) final 0$", p.stderr, re.M)[1])
        if previous:
            require(calls == previous[0] and visits <= 2 * previous[1] + 16 and
                    classes <= 2 * previous[2] + 16 and work <= 2 * previous[3] + 32, (previous, p))
        previous = (calls, visits, classes, work)
        print(f"scalars={n} visits={visits} classes={classes} work={work} attempts={calls} "
              f"peak_bytes={peak} final=0", flush=True)


def faults(build, sanitize):
    probe = instrument(build, "fault", sanitize)
    calls, peak = measured(probe, "bbbb")
    print(f"fault attempts={calls} peak_bytes={peak} final=0", flush=True)
    for i in range(1, calls + 1):
        for mode in ("once", "repeat"):
            p = probe(str(i), mode)
            oom = re.search(r"OutOfMemoryException|MEO [^\n]*(?:failed|out of memory)", p.stderr)
            require((p.returncode == 1 and oom and "uncaught exception 'Failed'" not in p.stderr)
                    or (p.returncode == 0 and p.stdout.strip() == "bbbb"), p)
    require(measured(probe, "bbbb") == (calls, peak), "unclean retry")
    print(f"PASS {2*calls} regex allocation faults, final 0 and clean retry", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true", help="ASan/UBSan for POSIX probes")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-regex-") as folder:
        build = SimpleNamespace(compiler=args.compiler.resolve(), root=Path(folder).resolve())
        for name in ("baseline", "profile"):
            profile(build, name, args.sanitize)
        growth(build, args.sanitize)
        faults(build, args.sanitize)


if __name__ == "__main__":
    main()
