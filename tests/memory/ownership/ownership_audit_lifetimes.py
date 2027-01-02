"""Phase 31.4–5. Resolve weak and callable return dependencies after dispatch."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.allocations import audit_allocations, audit_compiler_cleanup
from tests.support.rollback import PublishedProject

VALID = TESTS / "memory/ownership/runtime/phase31_lifetimes.meo"
EXPECTED = "42\n" + "\n".join(["true"] * 6)
ITEM = """alias Read = int64 Function();
alias Pick = weak Item Function(weak Item);
class Item {
    weak Item self() { return this; }
    int64 number() { return 42; }
}
weak Item identity(weak Item itemView) { return itemView; }
"""
START = "    own Item itemOwner = new Item();\n    weak Item itemView = &itemOwner;\n"


def cases():
    for helper, setup, expr in [
        ("", "", "identity(itemView)"),
        ("weak Item pass(weak Item arg) { return identity(arg); }", "", "pass(itemView)"),
        ("weak T echo<T : object>(weak T arg) { return arg; }", "", "echo(itemView)"),
        ("weak T echo<T : object>(weak T arg) { return arg; }", "", "echo<Item>(itemView)"),
        ("", "weak Item copyView = identity(itemView);", "copyView"),
        ("", "", "itemOwner.self()"),
        ("", "Pick pick = identity;", "pick(itemView)"),
        ("", "Pick pick = identity;", "pick?.(itemView)"),
        ("Pick pass(Pick fnValue) { return fnValue; }", "Pick pick = pass(identity);", "pick(itemView)"),
        ("class Box { embed Item itemChild; } weak Box pass(weak Box boxView) { return boxView; }",
         "own Box boxOwner = new Box(); boxOwner.itemChild = new Item(); weak Box boxView = &boxOwner;", "&pass(boxView)?.itemChild"),
        ("class Box { embed Item itemChild; }", "own Box boxOwner = new Box(); boxOwner.itemChild = new Item(); "
         "weak Box boxView = &boxOwner; own List<weak Box> listOwner = new List<weak Box>(); listOwner.add(boxView);",
         "listOwner[0]?.itemChild"),
        ("", "weak Item resultView = otherView; switch (flagValue) { case true: resultView = identity(itemView); "
         "default: resultView = identity(itemView); }", "resultView"),
        ("weak Item pick({weak Item firstView, weak Item last}) { return firstView; }", "",
         "pick(last = otherView, firstView = itemView)"),
        ("weak Item choose(weak Item aView, weak Item bView, bool f) { if (f) { return aView; } return bView; }",
         "own Item next = new Item(); weak Item nextView = &next;", "choose(itemView, nextView, flagValue)"),
        ("", "weak Item resultView = identity(itemView); if (flagValue) { resultView = itemOwner.self(); }", "resultView"),
        ("class Box { embed Item itemChild; weak Item child() { return this?.itemChild; } }",
         "own Box boxOwner = new Box(); boxOwner.itemChild = new Item();", "boxOwner.child()"),
        ("class A { virtual weak Item get(weak Item aView) { return aView; } }\n"
         "class B extends A { override weak Item get(weak Item bView) { return identity(bView); } }",
         "own B obj = new B(); weak A objView = &obj;", "objView?.get(itemView)"),
        ("", "own List<weak Item> items = new List<weak Item>(); items.add(itemView);", "items[0]"),
        ("", "own List<weak Item> items = new List<weak Item>(); items.add(identity(itemView));",
         "identity(items[0])"),
        ("", "own Map<string, weak Item> map = new Map<string, weak Item>(); map.insert(\"key\", itemView);",
         'map["key"]'),
        ("", "own Map<string, weak Item> map = new Map<string, weak Item>(); map[\"key\"] = itemView;",
         'map["key"]'),
        ("", "own Map<weak Item, weak Item> map = new Map<weak Item, weak Item>(); map.insert(otherView, itemView);",
         "map[otherView]"),
    ]:
        yield helper, setup, "return " + expr + ";", "weak Item"
    for key, value, result in [("itemView", "otherView", "keyView"), ("otherView", "itemView", "valueView")]:
        setup = "own Map<weak Item, weak Item> map = new Map<weak Item, weak Item>(); "
        setup += f"map.insert({key}, {value});"
        yield "", setup, "for (weak Item keyView, weak Item valueView in map) { return " + result + "; } return null;", "weak Item"
    yield "Read bind(weak Item arg) { return arg?.number; }", "", "return bind(itemView);", "Read"
    yield "", "own Set<weak Item> setOwner = new Set<weak Item>(); setOwner.add(itemView);", (
        "for (weak Item keyView in setOwner) { return keyView; } return null;"), "weak Item"
    yield "Read relay(Read readValue) { return readValue; }", "Read fnValue = itemOwner.number;", "return relay(fnValue);", "Read"


def invalid():
    for helper, setup, statement, result in cases():
        source = ITEM + helper + "\n" + result + " bad(weak Item otherView, bool flagValue) {\n" + START + setup + "\n"
        line = source.count("\n") + 1
        source += "    " + statement + "\n}\nvoid main() {}\n"
        kind = "callable" if result == "Read" else "weak reference"
        yield source, f"cannot return a {kind} whose owner expires on return", line


def project(root, compiler):
    invoke(root, compiler, "create", "cli", "lifetimes")
    app = root / "lifetimes"
    source = app / "src/lifetimes/main.meo"
    exe = app / "build" / ("lifetimes" + compiler.suffix)
    prefix = "module lifetimes;\n"
    source.write_text(prefix + VALID.read_text(encoding="utf-8"), encoding="utf-8")
    invoke(app, compiler, "check")
    invoke(app, compiler, "build")
    invoke(app, compiler, "build", "--debug")
    if invoke(app, compiler, "run").stdout.strip() != EXPECTED:
        raise RuntimeError("unexpected weak return control output")
    published = PublishedProject(app, compiler, exe)
    published.verify(EXPECTED)
    for i, (program, message, line) in enumerate(invalid(), 1):
        source.write_text(prefix + program, encoding="utf-8")
        published.reject(i, message, line + 1)
    published.verify(EXPECTED)
    print("PASS lifetime controls, forwarding and collection rejections with rollback", i, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=["project", "allocations"])
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo-lifetimes-") as folder:
        root = Path(folder).resolve()
        if args.only != "allocations":
            project(root, compiler)
        if args.only != "project":
            audit_allocations(root, compiler, VALID, EXPECTED)
            bad = []
            for i, (program, _, _) in enumerate(invalid()):
                path = root / f"reject{i}.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, compiler, VALID, *bad)
