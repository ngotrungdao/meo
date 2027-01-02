"""Compiler and runtime memory accounting, fault injection and recovery."""
from pathlib import Path
import re
import subprocess
import sys
from time import perf_counter

from .compiler import toolchain
from .project import invoke

FIX = Path(__file__).resolve().parents[1]


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def run(cmd, cwd, expected=0):
    start = perf_counter()
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=60)
    elapsed = round((perf_counter() - start) * 1000, 2)
    check(p.returncode == expected, (cmd[0], p.returncode, p.stdout, p.stderr))
    return p, elapsed


def ledger(exe, folder, output, args=()):
    p, _ = run([exe, *args], folder)
    report = p.stderr
    if sys.platform != "win32":
        # POSIX ASan prints this once on the first task context switch.
        warning = re.match(r"==\d+==WARNING: ASan doesn't fully support makecontext/swapcontext "
                           r"functions and may produce false positives in some cases!\n", report)
        if warning:
            print(warning[0], end="", file=sys.stderr)
            report = report[warning.end():]
    match = re.fullmatch(r"peak (\d+) final 0\s+allocation attempts (\d+)\s*", report)
    check(match and p.stdout.strip() == output, (p.stdout, p.stderr))
    return dict(peak_bytes=int(match[1]), attempts=int(match[2]), final_bytes=0)


def audit_failures(exe, folder, expected, attempts):
    """Inject every allocation failure, once and persistently."""
    allowed = re.compile(
        r"(?m)^MEO (?:.*allocation failed|weak handle acquisition failed|"
        r"exception storage failed)$|OutOfMemoryException"
    )
    for failure in range(1, attempts + 1):
        for mode in ("single", "repeat"):
            result = subprocess.run([str(exe), str(failure), mode], cwd=folder,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    text=True, timeout=30)
            if not re.search(r"(?m)^peak \d+ final 0$", result.stderr):
                raise RuntimeError(
                    f"allocation failure {failure} ({mode}) left tracked bytes:\n"
                    f"{result.stdout}{result.stderr}"
                )
            if result.returncode == 0:
                if result.stdout.strip() != expected:
                    raise RuntimeError(
                        f"allocation failure {failure} ({mode}) changed output:\n"
                        f"{result.stdout}{result.stderr}"
                    )
            elif result.returncode != 1 or not allowed.search(result.stderr):
                raise RuntimeError(
                    f"unexpected allocation failure {failure} ({mode}) result "
                    f"{result.returncode}:\n{result.stdout}{result.stderr}"
                )


def audit_compiler_cleanup(root, c, valid, *rejections):
    # Reuse the compiler arena probe for success, rejection, retry and
    # persistent failures. Its allocation hooks are confined to this binary.
    repo = FIX.parent
    from compiler_sources import sources
    includes = ["compiler/include", "compiler/src", "driver", "runtime", "third_party/tomlc17"]
    units = [unit for group in ("core", "sema", "frontend", "codegen") for unit in sources(group)]
    cc = toolchain(c) if sys.platform == "win32" else ["/usr/bin/clang"]
    exe = root / ("arena" + c.suffix)
    invoke(root, *cc, "-std=c99", "-DCOMPILER_PROBE",
           *["-I" + str(repo / folder) for folder in includes],
           FIX / "memory/allocations/providers/allocation_probe.c", *units, "-lm",
           *(["-liconv"] if sys.platform == "darwin" else []), "-o", exe)
    report = invoke(root, exe, valid, *rejections)
    if "PASS compiler arena cleanup" not in report.stdout:
        raise RuntimeError(report)
    print(report.stdout.strip(), flush=True)


def allocation_probe(root, c, source):
    invoke(root, c, "--emit-c", source, "program.c")
    probe = root / ("tracked" + c.suffix)
    invoke(root, *toolchain(c), "-std=c99", "-DMEO_RUNTIME_VALIDATE",
           "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_LIVE_BYTES", "-I", root,
           FIX / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", probe)
    return probe


def audit_allocations(root, c, source, expected, *, sweep=True):
    probe = allocation_probe(root, c, source)
    stats = ledger(probe, root, expected, ["count"])
    if not sweep:
        print("PASS runtime allocation ledger", stats, flush=True)
        return
    audit_failures(probe, root, expected, stats["attempts"])
    if ledger(probe, root, expected, ["count"]) != stats:
        raise RuntimeError("allocation totals changed after retry")
    print("PASS allocation failures, once and persistent", stats, flush=True)
