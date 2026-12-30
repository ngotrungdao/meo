"""Phase 31.7–8. Isolate roots, parked channel operations and nested copies."""
from pathlib import Path
import sys

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import re
import shutil
import tempfile

from tests.support.compiler import toolchain
from tests.concurrency.tasks.scheduler import FIX, run
from tests.interop.resources.permanent_fields import HERE as NATIVE
from tests.support.allocations import audit_compiler_cleanup
from tests.language.records.destruction_effects import SAFE
from tests.support.rollback import PublishedProject


CASES = FIX / "memory/ownership/ownership_audit/channels"


def source(name):
    return (CASES / (name + ".meo")).read_text(encoding="utf-8") + "\n"


PAYLOAD = source("payload")
TRANSFER = source("transfer")
# The static root needs the established atomic_safe token factory and release.
PROGRAM = SAFE + PAYLOAD + source("roots") + source("transitions") + TRANSFER + """
void main() {
    roots();
    transitions();
    transferParcel();
    parentAlive(4);
    print("independent roots and snapshots");
}
"""
EXPECTED = "independent roots and snapshots"
CHECKS = """
extern "C" atomic_safe void queues(int64 v_tx, int64 v_rx, int64 v_accepted, int64 v_done);
extern "C" int64 children_left();
extern "C" void copy_stage(int64 v_n);
"""
SUPPORT = """import std.console { print };
exception Wrong { int64 v_line; }
void verify(bool v_ok, int64 v_line) {
    if (!v_ok) { throw Wrong(v_line); }
}
"""


def invalid():
    # Keep both spellings on the same lines. Check the diagnostic on the
    # use itself, including after specializing the generic caller.
    pointer = ('extern "C" struct Address { NativePtr v_pointer as "ptr"; }\n'
               'extern "C" struct Nested { Address v_data as "data"; }')
    for declarations, setup, statement, reason in [
        ("class Box {}", "Box s_a = new Box();",
         "Isolate<void> s_bad = isolate { Box w_view = s_a; };", "isolate capture 's_a'"),
        ("class Box {}", "Box s_a = new Box(); Box w_a = s_a;",
         "Isolate<void> s_bad = isolate { Box w_view = w_a; };", "isolate capture 'w_a'"),
        ("", "", "Isolate<void> s_bad = isolate { w_buf[0] = 1; };", "isolate capture 'w_buf'"),
        ("", "", "Task<void> s_bad = async { w_buf[0] = 1; };", "cannot capture a scoped NativeBuffer"),
        (pointer, "Nested v_n;", "Isolate<void> s_bad = isolate { Nested v_a = v_n; };",
         "isolate capture 'v_n'"),
        (pointer, "Nested v_n;", "Task<void> s_bad = async { Nested v_a = v_n; };",
         "containing a native pointer"),
        ('extern "C" struct Plain { int64 v_id as "id"; }', "Plain v_n;",
         "Isolate<void> s_bad = isolate { Plain v_a = v_n; };", "isolate capture 'v_n'"),
        ('extern "C" int64 field_opens();', "",
         "unsafe { Task<void> s_bad = async { field_opens(); }; }", "unsafe block"),
        ('extern "C" int64 field_opens();', "",
         "unsafe { Isolate<void> s_bad = isolate { field_opens(); }; }", "unsafe block"),
        ("", "Channel<int64> s_q = new Channel<int64>(1, 8); Receiver<int64> v_rx = s_q.receiver();",
         "ReceiveResult<int64> v_read = v_rx.tryReceive(); int64 v_bad = v_read.value;",
         "before reading value"),
    ]:
        borrowed = "w_buf[" in statement
        parameter = ", NativeBuffer w_buf" if borrowed else ""
        inputs = ("    NativeBuffer s_buffer = new NativeBuffer(1);\n"
                  "    NativeBuffer w_buffer = s_buffer;\n") if borrowed else ""
        argument = ", w_buffer" if borrowed else ""
        for params, value, args in [("", "int64", ""), ("<T : value>", "T", "<int64>")]:
            prefix = (declarations + "\nvoid test" + params + "(" + value +
                      " v_unused" + parameter + ") {\n    " + setup + "\n    ")
            body = (prefix + statement + "\n}\nvoid main() {\n" + inputs +
                    "    test" + args + "(1" + argument + ");\n}\n")
            yield body, reason, prefix.count("\n") + 1


def project(root, c):
    run(root, c, "create", "cli", "parcels")
    app = root / "parcels"
    src = app / "src/parcels/main.meo"
    exe = app / "build" / ("parcels" + c.suffix)
    shutil.copyfile(NATIVE / "provider.c", app / "provider.c")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.c"\n')
    prefix = "module parcels;\n"
    src.write_text(prefix + PROGRAM, encoding="utf-8")
    run(app, c, "check")
    run(app, c, "build")
    run(app, c, "build", "--debug")
    for command in [(c, "run"), (exe.parent / "debug" / exe.name,)]:
        p = run(app, *command)
        if p.stdout.strip() != EXPECTED or "MEO " in p.stderr:
            raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    for i, (body, message, line) in enumerate(invalid(), 1):
        src.write_text(prefix + body, encoding="utf-8")
        published.reject(i, message, line + 1)
    published.verify(EXPECTED)
    print(f"PASS isolate and channel project, release/debug rollback, {i} rejections", flush=True)


def compiler_cleanup(root, c):
    good = root / "good.meo"
    good.write_text(SUPPORT + PAYLOAD + """
void main() {
    Channel<Parcel> s_box = new Channel<Parcel>(1, 65536);
    post(s_box.sender(), 1);
    takeParcel(s_box.receiver(), 1);
}
""", encoding="utf-8")
    bad = []
    for i, (body, _, _) in enumerate(invalid()):
        path = root / (f"reject{i}.native.meo" if 'extern "C"' in body else f"reject{i}.meo")
        path.write_text(body, encoding="utf-8")
        bad.append(path)
    audit_compiler_cleanup(root, c, good, *bad)


def build_probe(root, c, program, workers, *options):
    src = root / "channels.meo"
    # Only the instrumented copy may inspect private runtime queues.
    src.write_text(program.replace("// @track ", "") + CHECKS, encoding="utf-8")
    exe = root / ("channels" + c.suffix)
    run(root, c, "--emit-c", "--c-header", CASES / "checks.h", src, "program.c")
    run(root, *toolchain(c), "-I", root, "-I", FIX, "-I", NATIVE, "-I", CASES,
        "-I", c.parent / "stdlib", "-DISOLATE_PROBE", "-DMEO_RUNTIME_VALIDATE",
        "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_DENIAL",
        "-DMEO_REQUIRE_DENIAL", f"-DMEO_WORKERS={workers}", *options,
        CASES / "account.c", "-lm", "-o", exe)
    return exe


def tracked(root, exe, *args, budget=10000, status=0, output="", samples, drains):
    p = run(root, exe, *args, status=status, timeout=20,
            env=dict(os.environ, MEO_CLEANUP_BUDGET=str(budget)))
    report = re.search(r"^samples (\d+) drains (\d+) accepted (\d+) pending (\d+) retired 0$",
                       p.stderr, re.M)
    if (not report or int(report[1]) != samples or int(report[2]) != drains or
            not int(report[4]) or (not status and not int(report[3])) or
            not re.search(r"^peak \d+ final 0$", p.stderr, re.M) or
            p.stdout.strip() != output or "unobserved" in p.stderr):
        raise RuntimeError((samples, drains, p))
    return p.stderr


def runtime(root, c):
    for workers in (1, 2):
        exe = build_probe(root, c, PROGRAM, workers, "-DTEST_ROOTS")
        for budget in (10000, 0):
            stats = tracked(root, exe, "count", budget=budget, output=EXPECTED, samples=18, drains=2)
            if "native owners 5 releases 5 pending 0 descendants 0" not in stats:
                raise RuntimeError(stats)
            print(f"PASS workers={workers} cleanup={budget}\n{stats.strip()}", flush=True)


def allocations(root, c):
    # The only child runs between the markers. Its two siblings on the
    # local scheduler are parked, and the parent awaits that child.
    program = SUPPORT + PAYLOAD.replace("// @fault ", "") + TRANSFER + """
void main() { transferParcel(); print("delivered once"); }
"""
    exe = build_probe(root, c, program, 1)

    def clean():
        stats = tracked(root, exe, "count", output="delivered once", samples=6, drains=2)
        stages = [int(n) for n in re.findall(r"^stage \d+ attempts (\d+)$", stats, re.M)]
        if len(stages) != 4 or not (0 < stages[0] < stages[1] < stages[2] < stages[3] <= 512):
            raise RuntimeError(stats)
        return stages

    stages = clean()
    for i, label in enumerate(("snapshot", "delivery")):
        before, after = stages[2*i:2*i+2]
        for site in range(before + 1, after + 1):
            for mode in ("single", "repeat"):
                stats = tracked(root, exe, str(site), mode, status=1, samples=2 + 3*i, drains=1 + i)
                # Persistent denial also prevents the parent from allocating
                # its IsolateException when it observes the child's failure.
                expected = ("MEO exception storage failed" if mode == "repeat" else
                            "MEO uncaught exception 'IsolateException'")
                if (f"denied allocation {site}" not in stats.splitlines() or
                        f"stage {2*i+1} attempts {before}" not in stats.splitlines() or
                        expected not in stats):
                    raise RuntimeError((label, site, mode, stats))
        if clean() != stages:
            raise RuntimeError("allocation markers moved during retry")
        print(f"PASS {label}, {after-before} single and persistent denials, empty queues and retry",
              flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    checks = (project, runtime, allocations, compiler_cleanup)
    parser.add_argument("--only", nargs="+", choices=[fn.__name__ for fn in checks])
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo-channels-") as folder:
        for check in checks:
            if not args.only or check.__name__ in args.only:
                check(Path(folder).resolve(), compiler)
