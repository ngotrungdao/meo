"""Phase 29 project, method dispatch, ownership and allocation checks."""
import argparse
from pathlib import Path
import re
import sys
import tempfile

from class_copy import audit_failures
from phase11_baseline import ledger
from phase25c import toolchain
from phase28c import HEADER, PREFIX, invoke

FIX = Path(__file__).resolve().parents[1] / "fixtures"
PROGRAM = (FIX / "phase29.meo").read_text(encoding="utf-8")
EXPECTED = """7
19
4
5
13
true
5
true
9
23
true
9
true
original
fallback
empty
weak
strong
nested"""

# Cancellation must release the concrete native field after a suspended
# handler's strong owner has left scope. A thrown constructor also owns it.
NATIVE = PREFIX.replace("module owners;", "module widgets;") + """
exception Failed {}
class Derived extends Box {
    NativeResource<drop_item> e_second;
    constructor(bool v_fail) {
        unsafe { this.e_second = transfer makeItem(); }
        if (v_fail) { throw Failed(); }
    }
}
class Container { Box e_owner; }
void main() {
    {
        Container s_holder = new Container();
        s_holder.e_owner = new Derived(false);
        Box w_first = s_holder.e_owner;
        try { s_holder.e_owner = new Derived(true); }
        catch (Failed v_error) { print(w_first != null); }
        s_holder.e_owner = null;
        print(w_first == null);
    }
    {
        Task<void> s_job = async {
            Box s_temp = new Derived(false);
            print("ready");
            yield(10000);
        };
        yield();
    }
    yield();
    unsafe { print(drop_count()); }
}
"""

LIBRARY = """module api;\nimport std.console { print };
public class Parent {
    int64 _v_state = 4;
    protected int64 v_offset = 3;
    protected virtual int64 read() { return this?._v_state; }
    virtual void receive(int64 v_input) { print(v_input); }
}
"""

CROSS_MODULE = """module widgets;
import api { Parent };
import std.console { print };
class Child extends Parent {
    int64 _v_state = 8;
    override int64 read() { return (super?.read() ?? 0) + (this?._v_state ?? 0); }
    int64 offset(Child w_child) { return w_child?.v_offset ?? 0; }
    void test(Holder w_holder) { super?.receive(clear(w_holder)); }
}
class Holder { Child e_child; }
int64 clear(Holder w_holder) { w_holder?.e_child = null; return 42; }
void main() {
    Holder s_holder = new Holder();
    s_holder.e_child = new Child();
    Child w_view = s_holder.e_child;
    print(w_view?.read());
    print(w_view?.offset(w_view));
    Holder w_holder = s_holder;
    w_view?.test(w_holder);
    print(w_view == null);
}
"""

BAD = [
    ("class X { constructor() {} constructor() {} }", "duplicate constructor"),
    ("class X { void f(int64 v_n) {} void f(bool v_b) {} }", "duplicate method"),
    ("class X { final int64 v_n; constructor() {} constructor(int64 v_n) { this.v_n = v_n; } }",
     "must initialize"),
    ("class B { virtual void f() {} } class D extends B { protected override void f() {} }",
     "preserve base visibility"),
    ("class B { protected int64 v_n; } class D extends B { void edit(B w_x) { w_x?.v_n = 1; } }",
     "protected member"),
    ("class B { protected void f() {} } class S extends B {} "
     "class D extends B { void edit(S w_x) { w_x?.f(); } }", "protected member"),
    ("abstract class B { abstract void f(); } class D extends B { override void f() { super?.f(); } }",
     "concrete base method"),
    ("class B {} class D extends B { constructor() { super?.work(); } }", "constructor"),
    ("class B {} class X {} void bad() { B s_owner = new X(); }", "constructor must match"),
    ("abstract class B {} void bad() { B s_owner = new B(); }", "abstract class"),
    ("class B {} class D extends B {} class X { B e_b; } "
     "void bad() { X s_x = new X(); D s_d = new D(); s_x.e_b = s_d; }", "requires new"),
    ("class B {} class D extends B {} void bad() { List<embed D> s_d = new List<embed D>(); "
     "List<embed B> w_b = s_d; }", "weak reference"),
    ("class B { virtual void work() {} } class D extends B { override void work() { yield(); } } "
     "void bad() { B s_item = new D(); try {} finally { s_item.work(); } }", "suspend"),
]


def project(root, c):
    invoke(root, c, "create", "cli", "widgets")
    app = root / "widgets"
    src = app / "src/widgets/main.meo"
    exe = app / "build" / ("widgets" + c.suffix)
    good = "module widgets;\n" + PROGRAM

    def exercise(source, expected):
        src.write_text(source, encoding="utf-8")
        invoke(app, c, "check")
        invoke(app, c, "build")
        if invoke(app, c, "run").stdout.strip() != expected:
            raise RuntimeError("release output mismatch")
        invoke(app, c, "build", "--debug")
        output = invoke(app, exe.parent / "debug" / exe.name).stdout.strip()
        if output != expected:
            raise RuntimeError((output, expected))

    api = app / "src/api"
    api.mkdir()
    (api / "parent.meo").write_text(LIBRARY, encoding="utf-8")
    exercise(CROSS_MODULE, "12\n3\ntrue")
    exercise(good, EXPECTED)
    saved = exe.read_bytes()
    for program, diagnostic in BAD:
        src.write_text("module widgets;\n" + program + "\nvoid main() {}\n", encoding="utf-8")
        for command in ("check", "build"):
            try:
                p = invoke(app, c, command, status=1)
            except RuntimeError as exc:
                raise RuntimeError((program, diagnostic, command)) from exc
            if diagnostic not in p.stderr or not re.search(r"main\.meo:\d+:", p.stderr):
                raise RuntimeError((program, diagnostic, p))
        if exe.read_bytes() != saved:
            raise RuntimeError("rejection replaced the last good program")
    if invoke(app, exe).stdout.strip() != EXPECTED:
        raise RuntimeError("last good program no longer runs")
    print("PASS class project, release, debug and rollback", len(BAD), flush=True)
    (app / "provider.h").write_text(HEADER, encoding="utf-8")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.h"\n')
    exercise(NATIVE, "true\ntrue\nready\n6")
    print("PASS native derived cleanup, constructor failure and task cancellation", flush=True)


def audit_compiler_cleanup(root, c, valid, *rejections):
    # Reuse the compiler arena probe for success, rejection, retry and
    # persistent failures. Its allocation hooks are confined to this binary.
    repo = FIX.parents[1]
    sys.path.insert(0, str(repo / "scripts"))
    from compiler_sources import sources
    includes = ["compiler/include", "compiler/src", "driver", "runtime", "third_party/tomlc17"]
    units = [unit for group in ("core", "sema", "frontend", "codegen") for unit in sources(group)]
    cc = toolchain(c) if sys.platform == "win32" else ["/usr/bin/clang"]
    exe = root / ("arena" + c.suffix)
    invoke(root, *cc, "-std=c99", "-DCOMPILER_PROBE",
           *["-I" + str(repo / folder) for folder in includes],
           FIX / "allocation_probe.c", *units, "-lm",
           *(["-liconv"] if sys.platform == "darwin" else []), "-o", exe)
    report = invoke(root, exe, valid, *rejections)
    if "PASS compiler arena cleanup" not in report.stdout:
        raise RuntimeError(report)
    print(report.stdout.strip(), flush=True)


def compiler_cleanup(root, c):
    audit_compiler_cleanup(root, c, FIX / "phase29.meo",
                           FIX / "reject_override_visibility.meo",
                           FIX / "reject_syntax_constructor_overload.meo",
                           FIX / "reject_syntax_method_overload.meo")


def audit_allocations(root, c, source, expected, *, sweep=True):
    invoke(root, c, "--emit-c", source, "program.c")
    probe = root / ("tracked" + c.suffix)
    invoke(root, *toolchain(c), "-std=c99", "-DMEO_RUNTIME_VALIDATE",
           "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_LIVE_BYTES", "-I", root,
           FIX / "allocation_probe.c", "-lm", "-o", probe)
    stats = ledger(probe, root, expected, ["count"])
    if not sweep:
        print("PASS runtime allocation ledger", stats, flush=True)
        return
    audit_failures(probe, root, expected, stats["attempts"])
    if ledger(probe, root, expected, ["count"]) != stats:
        raise RuntimeError("allocation totals changed after retry")
    print("PASS allocation failures, once and persistent", stats, flush=True)


def allocations(root, c):
    audit_allocations(root, c, FIX / "phase29.meo", EXPECTED)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=("project", "allocations", "compiler_cleanup"))
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo-classes-") as work:
        for check in (project, allocations, compiler_cleanup):
            if not args.only or check.__name__ == args.only:
                check(Path(work).resolve(), compiler)
