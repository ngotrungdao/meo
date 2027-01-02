"""Offline worker retirement, task cleanup and weak dispatch across suspension."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import shutil
import tempfile
from unittest.mock import patch

from meow.tests.integration.graphics.sdl import toolchain
from tests.support.project import invoke
from tests.interop.resources.permanent_fields import EXPECTED, FIELDS, FIX, HERE, LIFETIME
from tests.support.rollback import PublishedProject


CASES = FIX / "memory/ownership/ownership_audit"
EXHAUSTED = "MEO task cancellation cleanup budget exhausted"


def build_project(root, compiler, name, program, *, native=False):
    invoke(root, compiler, "create", "cli", name)
    app = root / name
    source = app / "src" / name / "main.meo"
    source.write_text(f"module {name};\n" + program, encoding="utf-8")
    if native:
        shutil.copyfile(HERE / "provider.c", app / "provider.c")
        with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[native]\nsource = "provider.c"\n')
    invoke(app, compiler, "check")
    invoke(app, compiler, "build")
    invoke(app, compiler, "build", "--debug")
    return app, source, app / "build" / (name + compiler.suffix)


def tracked(root, compiler, source, *, header=None, retry=False):
    headers = ("--c-header", header) if header else ()
    invoke(root, compiler, "--emit-c", *headers, source, "program.c")
    probe = HERE / "account.c" if header else FIX / "memory/allocations/providers/allocation_probe.c"
    if retry:
        probe = CASES / "submission.c"
    flags = ("-DMEO_WORKER_ERROR_PROBE", "-DMEO_WORKER_RETRY_PROBE") if retry else ()
    exe = root / ("tracked" + compiler.suffix)
    invoke(root, *toolchain(compiler), "-I", root, "-I", FIX, "-I", HERE,
           "-I", CASES, "-I", compiler.parent / "stdlib", "-DMEO_RUNTIME_VALIDATE",
           "-DISOLATE_PROBE", "-DMEO_WORKERS=1", "-DMEO_REPORT_LIVE_BYTES",
           *flags, probe, "-lm", "-o", exe)
    return exe


def verify(app, args, expected, *, budget=10000, warnings=0, ledger=False, owners=None):
    with patch.dict(os.environ, MEO_CLEANUP_BUDGET=str(budget)):
        result = invoke(app, *args)
    if (result.stdout.strip() != expected or "unobserved" in result.stderr or
            result.stderr.count(EXHAUSTED) != warnings):
        raise RuntimeError((budget, expected, result))
    if ledger and not re.search(r"^peak \d+ final 0$", result.stderr, re.M):
        raise RuntimeError(("runtime allocation ledger", result))
    if owners is not None:
        balance = f"owners {owners} releases {owners} pending 0"
        if balance not in result.stderr.splitlines():
            raise RuntimeError(("native retirement", balance, result))
        print(f"budget {budget} / {balance} / 0 live bytes", flush=True)


def workers(root, compiler):
    app, source, exe = build_project(root, compiler, "leases", LIFETIME, native=True)
    audit = tracked(root, compiler, source, header=HERE / "provider.h")
    for budget in (10000, 0):
        expected = EXPECTED if budget else "skipped user cleanup\n" + EXPECTED
        for args in ((compiler, "run"), (exe.parent / "debug" / exe.name,), (audit,)):
            verify(app, args, expected, budget=budget, warnings=int(budget == 0),
                   ledger=args == (audit,), owners=10 if args == (audit,) else None)

    submission = root / "submission.meo"
    submission.write_text(FIELDS + "\n" + (CASES / "submission.meo").read_text(encoding="utf-8"),
                          encoding="utf-8")
    audit = tracked(root, compiler, submission, header=CASES / "submission.h", retry=True)
    for budget in (10000, 0):
        verify(root, (audit,), "retry passed", budget=budget, ledger=True, owners=2)
    print("PASS field cancellation, late completion, failed submission and two-lease retry", flush=True)


def receivers(root, compiler):
    program = (CASES / "receivers.meo").read_text(encoding="utf-8")
    app, source, exe = build_project(root, compiler, "receivers", program)
    expected = "weak dispatch passed"
    verify(app, (compiler, "run"), expected)
    verify(app, (exe.parent / "debug" / exe.name,), expected)
    verify(app, (tracked(root, compiler, source),), expected, ledger=True)

    published = PublishedProject(app, compiler, exe)
    source.write_text("""module receivers;
void main() {
    int64 countValue = 1;
    own Task<void> childOwner = async {
        countValue = 42;
    };
}
""", encoding="utf-8")
    published.reject("task capture", "cannot modify captured binding 'countValue'", 5)
    published.verify(expected)
    print("PASS method, callback and indexed receiver replacement, capture rejection and rollback", flush=True)


def cleanup(root, compiler):
    unwind = tracked(root, compiler, FIX / "concurrency/tasks/runtime/task_capture_unwind.meo")
    verify(root, (unwind,), "42\noriginal updated\n99\n1\noriginal", ledger=True)
    budgets = tracked(root, compiler, FIX / "concurrency/tasks/runtime/task_budget_independent.meo")
    verify(root, (budgets,), "inner\nouter\ninner\nouter", budget=4, warnings=2, ledger=True)
    print("PASS mutable task locals, independent cleanup budgets and owner destruction", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=("workers", "receivers", "cleanup"))
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo-workers-") as folder:
        for test in (workers, receivers, cleanup):
            if not args.only or args.only == test.__name__:
                test(Path(folder).resolve(), compiler)
