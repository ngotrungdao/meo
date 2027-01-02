"""Phase 29 project, method dispatch, ownership and allocation checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

from tests.support.allocations import audit_compiler_cleanup, audit_allocations
import argparse
import re
import tempfile

from tests.interop.resources.transfer import HEADER, PREFIX
from tests.support.project import invoke

FIX = TESTS
PROGRAM = (FIX / "language/classes/runtime/phase29.meo").read_text(encoding="utf-8")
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
    embed NativeResource<drop_item> secondChild;
    constructor(bool failValue) {
        unsafe { this.secondChild = transfer makeItem(); }
        if (failValue) { throw Failed(); }
    }
}
class Container { embed Box owner = new Derived(false); }
void main() {
    {
        own Container holder = new Container();
        weak Box firstView = &holder.owner;
        try { holder.owner = new Derived(true); }
        catch (Failed errorValue) { print(firstView != null); }
        holder.owner = new Box();
        print(firstView == null);
    }
    {
        own Task<void> job = async {
            own Box temp = new Derived(false);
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
    int64 _state = 4;
    protected int64 offsetValue = 3;
    protected virtual int64 read() { return this?._state; }
    virtual void receive(int64 inputValue) { print(inputValue); }
}
"""

CROSS_MODULE = """module widgets;
import api { Parent };
import std.console { print };
class Child extends Parent {
    int64 _state = 8;
    override int64 read() { return (super?.read() ?? 0) + (this?._state ?? 0); }
    int64 offset(weak Child childView) { return childView?.offsetValue ?? 0; }
    void test(weak Holder holderView) { super?.receive(clear(holderView)); }
}
class Holder { embed Child childData = new Child(); }
int64 clear(weak Holder holderView) { holderView?.childData = new Child(); return 42; }
void main() {
    own Holder holder = new Holder();
    holder.childData = new Child();
    weak Child viewData = &holder.childData;
    print(viewData?.read() ?? -1);
    print(viewData?.offset(viewData) ?? -1);
    weak Holder holderView = &holder;
    viewData?.test(holderView);
    print(viewData == null);
}
"""

BAD = [
    ("class X { constructor() {} constructor() {} }", "duplicate constructor"),
    ("class X { void f(int64 nValue) {} void f(bool bValue) {} }", "duplicate method"),
    ("class X { final int64 nValue; constructor() {} constructor(int64 nValue) { this.nValue = nValue; } }",
     "must initialize"),
    ("class B { virtual void f() {} } class D extends B { protected override void f() {} }",
     "preserve base visibility"),
    ("class B { protected int64 nValue; } class D extends B { void edit(weak B xView) { xView?.nValue = 1; } }",
     "protected member"),
    ("class B { protected void f() {} } class S extends B {} "
     "class D extends B { void edit(weak S xView) { xView?.f(); } }", "protected member"),
    ("abstract class B { abstract void f(); } class D extends B { override void f() { super?.f(); } }",
     "concrete base method"),
    ("class B {} class D extends B { constructor() { super?.work(); } }", "constructor"),
    ("class B {} class X {} void bad() { own B ownerData = new X(); }", "constructor must match"),
    ("abstract class B {} void bad() { own B ownerData = new B(); }", "abstract class"),
    ("class B {} class D extends B {} class X { embed B b = new B(); } "
     "void bad() { own X xOwner = new X(); own D dOwner = new D(); xOwner.b = dOwner; }", "requires new"),
    ("class B {} class D extends B {} void bad() { own List<embed D> dOwner = new List<embed D>(); "
     "weak List<embed B> bView = &dOwner; }", "weak reference"),
    ("class B {} class D extends B {} void bad() { own List<embed D> items = new List<embed D>(); "
     "weak List<embed B> view; view = &items; }", "weak reference"),
    ("class B {} class D extends B {} class Store { embed List<embed D> items = new List<embed D>(); } "
     "void bad() { own Store store = new Store(); weak List<embed B> view = &store.items; }", "weak reference"),
    ("class B { virtual void work() {} } class D extends B { override void work() { yield(); } } "
     "void bad() { own B itemOwner = new D(); try {} finally { itemOwner.work(); } }", "suspend"),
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
    exercise(NATIVE, "true\ntrue\nready\n7")
    print("PASS native derived cleanup, constructor failure and task cancellation", flush=True)


def compiler_cleanup(root, c):
    audit_compiler_cleanup(root, c, FIX / "language/classes/runtime/phase29.meo",
                           FIX / "language/classes/invalid/reject_override_visibility.meo",
                           FIX / "language/classes/invalid/reject_syntax_constructor_overload.meo",
                           FIX / "language/classes/invalid/reject_syntax_method_overload.meo")


def allocations(root, c):
    audit_allocations(root, c, FIX / "language/classes/runtime/phase29.meo", EXPECTED)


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
