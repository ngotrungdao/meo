"""Phase 30.10. Checked enum conversions and explicit weak removal."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

VALID = TESTS / "language/numbers/runtime/phase30_10.meo"
PROJECT = VALID.read_text(encoding="utf-8")
EXPECTED = "range\nnegative\nbits\nmember\ndone"


def invalid():
    for statement, error in (
        ("own List<weak Item> items = new List<weak Item>(); items[0] = null;", "removeAt(index)"),
        ("own List<weak Item> items = new List<weak Item>(); items.replaceAt(0, null);", "removeAt(index)"),
        ('own Map<string, weak Item> map = new Map<string, weak Item>(); map["key"] = null;', "remove(key)"),
        ("own Map<weak Item, weak Item> map = new Map<weak Item, weak Item>(); "
         "own Item keyOwner = new Item(); map[&keyOwner] = null;", "remove(key)"),
        ("Bits nValue = Bits.fromUInt64();", "one positional uint64"),
        ("Bits nValue = Bits.fromUInt64(1, 2);", "one positional uint64"),
        ("int64 nValue = 1; Bits badValue = Bits.fromUInt64(nValue);", "expected uint64"),
        ("uint64 nValue = Bits.A.toUInt64(1);", "takes no arguments"),
        ("int64 nValue = Bits.A.tryToInt64();", "expected non-null"),
    ):
        yield "class Item {} flags Bits : uint64 { A }\nvoid main() { " + statement + " }", error
    yield "enum E { A uint64 toUInt64() { return 1; } } void main() {}", "conflicts with a built-in"
    yield "enum E { tryFromUInt64 } void main() {}", "conflicts with a built-in"


def project(root, c):
    invoke(root, c, "create", "cli", "widths")
    app = root / "widths"
    src = app / "src/widths/main.meo"
    exe = app / "build" / ("widths" + c.suffix)
    prefix = "module widths;\n"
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
        published.reject(i, message)
    published.verify(EXPECTED)
    expired = (TESTS / "language/ownership/runtime/weak_replacement_map.meo").read_text(encoding="utf-8")
    src.write_text(prefix + expired, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for image in (exe, exe.parent / "debug" / exe.name):
        failure = invoke(app, image, status=1)
        if "null or expired weak reference" not in failure.stderr:
            raise RuntimeError(failure)
    print("PASS enum conversions, explicit removal and rollback", i, flush=True)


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
