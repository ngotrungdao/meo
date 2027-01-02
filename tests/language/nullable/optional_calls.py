"""Phase 30.9. Optional calls, capture writes and guaranteed expiry."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.language.expression_cases import lifetime_cases

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

VALID = TESTS / "language/nullable/runtime/phase30_9.meo"
PROJECT = VALID.read_text(encoding="utf-8")
EXPECTED = "true\ntrue\ntrue\nmismatch\n-1\n3\n3\nlive!\ngone\n-2\n3\n4\n65\n17\n7\n10\n10"
DECL = """alias Read = int64 Function();
class Cell { int64 get() { return 1; } }
class Holder { embed Cell childData = new Cell(); embed Read fnChild;
    constructor() { this.fnChild.create(() { return 0; }); }
}
"""


def invalid():
    for _, program, error in lifetime_cases():
        yield program, error
    for body in (
        "own Cell cell = new Cell(); return cell.get;",
        "own Cell cell = new Cell(); Read fnValue; fnValue = cell.get; return fnValue;",
        "own Cell cell = new Cell(); Read fnValue = cell.get; return fnValue;",
        "own Cell cell = new Cell(); weak Cell cellView = &cell; return cellView?.get;",
        "int64 xValue = 1; own Read fnOwner = () { return xValue; }; weak Read fn = fnOwner; return fn;",
        "own Holder boxOwner = new Holder(); boxOwner.fnChild.create(() { return 1; }); return boxOwner.fnChild;",
        "own Holder boxOwner = new Holder(); boxOwner.childData = new Cell(); return boxOwner.childData?.get;",
    ):
        yield DECL + "Read bad() { " + body + " }\nvoid main() {}", "expires on return"
    for body in (
        "own Cell local = new Cell(); return &local;",
        "own Cell local = new Cell(); weak Cell copyView = &local; return copyView;",
        "own Holder boxOwner = new Holder(); boxOwner.childData = new Cell(); return &boxOwner.childData;",
        "own List<embed Cell> cells = new List<embed Cell>(); cells.add(new Cell()); return &cells[0];",
        "own Cell local = new Cell(); weak Cell copyView; copyView = &local; return copyView;",
    ):
        yield DECL + "weak Cell bad() { " + body + " }\nvoid main() {}", "expires on return"
    for body in (
        "int64 nValue = 0; own Read fnOwner = () { nValue = 2; return nValue; };",
        "weak Cell cellView; own Read fnOwner = () { cellView = null; return 1; };",
        "int64 nValue = 0; own Isolate<void> job = isolate { nValue = 2; };",
        "int64 nValue = 0; own Task<void> job = async { nValue = 2; };",
    ):
        yield DECL + "void main() { " + body + " }", "cannot modify captured binding"
    for label, message in (("badValue", "unknown named argument"), ("aValue", "duplicate argument")):
        yield ("void f({int64 aValue, int64 bValue}) {}\nvoid main() { f(aValue = 1,\n"
               + label + " =\n 2); }"), message
    yield ("void f(int64 nValue) {}\nvoid f<T : value>(T nValue) {}\n"
           "void main() { f(\"bad\"); }"), "expected int64"
    yield ("T f<T : value>(T xValue, T yValue) { return xValue; }\n"
           "void main() { f(true, \"bad\"); }"), "conflicting inferred types"


def project(root, c):
    invoke(root, c, "create", "cli", "calls")
    app = root / "calls"
    src = app / "src/calls/main.meo"
    exe = app / "build" / ("calls" + c.suffix)
    prefix = "module calls;\n"
    src.write_text(prefix + PROJECT, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
        p = invoke(app, *args)
        if p.stdout.strip() != EXPECTED:
            raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    for i, (program, message) in enumerate(invalid(), 1):
        src.write_text(prefix + program, encoding="utf-8")
        published.reject(i, message, 4 if message in ("unknown named argument", "duplicate argument") else None)
    published.verify(EXPECTED)
    print("PASS optional calls, lifetime diagnostics and rollback", i, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=["project", "allocations"])
    args = parser.parse_args()
    c = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        if args.only != "allocations":
            project(root, c)
        if args.only != "project":
            audit_allocations(root, c, VALID, EXPECTED)
            bad = []
            for i, (program, _) in enumerate(invalid()):
                path = root / f"reject{i}.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, VALID, *bad)
