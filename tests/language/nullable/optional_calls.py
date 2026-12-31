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
class Holder { Cell e_child; Read e_fn; }
"""


def invalid():
    for _, program, error in lifetime_cases():
        yield program, error
    for body in (
        "Cell s_cell = new Cell(); return s_cell.get;",
        "Cell s_cell = new Cell(); Read v_fn; v_fn = s_cell.get; return v_fn;",
        "Cell s_cell = new Cell(); Read v_fn = s_cell.get; return v_fn;",
        "Cell s_cell = new Cell(); Cell w_cell = s_cell; return w_cell?.get;",
        "int64 v_x = 1; Read s_fn = () { return v_x; }; Read w_fn = s_fn; return w_fn;",
        "Holder s_box = new Holder(); s_box.e_fn.create(() { return 1; }); return s_box.e_fn;",
        "Holder s_box = new Holder(); s_box.e_child = new Cell(); return s_box.e_child?.get;",
    ):
        yield DECL + "Read bad() { " + body + " }\nvoid main() {}", "expires on return"
    for body in (
        "Cell s_local = new Cell(); return s_local;",
        "Cell s_local = new Cell(); Cell w_copy = s_local; return w_copy;",
        "Holder s_box = new Holder(); s_box.e_child = new Cell(); return s_box.e_child;",
        "List<embed Cell> s_cells = new List<embed Cell>(); s_cells.add(new Cell()); return s_cells[0];",
        "Cell s_local = new Cell(); Cell w_copy; w_copy = s_local; return w_copy;",
    ):
        yield DECL + "weak Cell bad() { " + body + " }\nvoid main() {}", "expires on return"
    for body in (
        "int64 v_n = 0; Read s_fn = () { v_n = 2; return v_n; };",
        "Cell w_cell; Read s_fn = () { w_cell = null; return 1; };",
        "int64 v_n = 0; Isolate<void> s_job = isolate { v_n = 2; };",
        "int64 v_n = 0; Task<void> s_job = async { v_n = 2; };",
    ):
        yield DECL + "void main() { " + body + " }", "cannot modify captured binding"
    for label, message in (("v_bad", "unknown named argument"), ("v_a", "duplicate argument")):
        yield ("void f({int64 v_a, int64 v_b}) {}\nvoid main() { f(v_a = 1,\n"
               + label + " =\n 2); }"), message
    yield ("void f(int64 v_n) {}\nvoid f<T : value>(T v_n) {}\n"
           "void main() { f(\"bad\"); }"), "expected int64"
    yield ("T f<T : value>(T v_x, T v_y) { return v_x; }\n"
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
