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
weak Item identity(Item w_item) { return w_item; }
"""
START = "    Item s_item = new Item();\n    Item w_item = s_item;\n"


def cases():
    for helper, setup, expr in [
        ("", "", "identity(w_item)"),
        ("weak Item pass(Item w_arg) { return identity(w_arg); }", "", "pass(w_item)"),
        ("weak T echo<T : object>(T w_arg) { return w_arg; }", "", "echo(w_item)"),
        ("weak T echo<T : object>(T w_arg) { return w_arg; }", "", "echo<Item>(w_item)"),
        ("", "Item w_copy = identity(w_item);", "w_copy"),
        ("", "", "s_item.self()"),
        ("", "Pick v_pick = identity;", "v_pick(w_item)"),
        ("", "Pick v_pick = identity;", "v_pick?.(w_item)"),
        ("Pick pass(Pick v_fn) { return v_fn; }", "Pick v_pick = pass(identity);", "v_pick(w_item)"),
        ("class Box { Item e_item; } weak Box pass(Box w_box) { return w_box; }",
         "Box s_box = new Box(); s_box.e_item = new Item(); Box w_box = s_box;", "pass(w_box)?.e_item"),
        ("class Box { Item e_item; }", "Box s_box = new Box(); s_box.e_item = new Item(); "
         "Box w_box = s_box; List<weak Box> s_list = new List<weak Box>(); s_list.add(w_box);",
         "s_list[0]?.e_item"),
        ("", "Item w_result = w_other; switch (v_flag) { case true: w_result = identity(w_item); "
         "default: w_result = identity(w_item); }", "w_result"),
        ("weak Item pick({Item w_first, Item w_last}) { return w_first; }", "",
         "pick(w_last = w_other, w_first = w_item)"),
        ("weak Item choose(Item w_a, Item w_b, bool v_f) { if (v_f) { return w_a; } return w_b; }",
         "Item s_next = new Item(); Item w_next = s_next;", "choose(w_item, w_next, v_flag)"),
        ("", "Item w_result = identity(w_item); if (v_flag) { w_result = s_item.self(); }", "w_result"),
        ("class Box { Item e_item; weak Item child() { return this?.e_item; } }",
         "Box s_box = new Box(); s_box.e_item = new Item();", "s_box.child()"),
        ("class A { virtual weak Item get(Item w_a) { return w_a; } }\n"
         "class B extends A { override weak Item get(Item w_b) { return identity(w_b); } }",
         "B s_obj = new B(); A w_obj = s_obj;", "w_obj?.get(w_item)"),
        ("", "List<weak Item> s_items = new List<weak Item>(); s_items.add(w_item);", "s_items[0]"),
        ("", "List<weak Item> s_items = new List<weak Item>(); s_items.add(identity(w_item));",
         "identity(s_items[0])"),
        ("", "Map<string, weak Item> s_map = new Map<string, weak Item>(); s_map.insert(\"key\", w_item);",
         's_map["key"]'),
        ("", "Map<string, weak Item> s_map = new Map<string, weak Item>(); s_map[\"key\"] = w_item;",
         's_map["key"]'),
        ("", "Map<weak Item, weak Item> s_map = new Map<weak Item, weak Item>(); s_map.insert(w_other, w_item);",
         "s_map[w_other]"),
    ]:
        yield helper, setup, "return " + expr + ";", "weak Item"
    for key, value, result in [("w_item", "w_other", "w_key"), ("w_other", "w_item", "w_value")]:
        setup = "Map<weak Item, weak Item> s_map = new Map<weak Item, weak Item>(); "
        setup += f"s_map.insert({key}, {value});"
        yield "", setup, "for (Item w_key, Item w_value in s_map) { return " + result + "; } return null;", "weak Item"
    yield "Read bind(Item w_arg) { return w_arg?.number; }", "", "return bind(w_item);", "Read"
    yield "", "Set<weak Item> s_set = new Set<weak Item>(); s_set.add(w_item);", (
        "for (Item w_key in s_set) { return w_key; } return null;"), "weak Item"
    yield "Read relay(Read v_read) { return v_read; }", "Read v_fn = s_item.number;", "return relay(v_fn);", "Read"


def invalid():
    for helper, setup, statement, result in cases():
        source = ITEM + helper + "\n" + result + " bad(Item w_other, bool v_flag) {\n" + START + setup + "\n"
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
