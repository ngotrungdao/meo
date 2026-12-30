"""Check ordinary argument ownership and borrowed native locals through a CLI project."""
import argparse
from pathlib import Path
import tempfile

from phase28c import invoke
from phase29 import audit_allocations, audit_compiler_cleanup
from phase30_rollback import PublishedProject


HEADER = """#include <stdint.h>
static void change(int64_t *p) { *p += 1; }
static int64_t inspect(const int64_t *p) { return *p; }
"""
PREFIX = """module nav;
import std.console { print };
"""
MODEL = """class Item { int64 v_id; }
class Box {
    Item e_item;
    List<int64> e_items;
    constructor() { this.e_item = new Item(); this.e_items = new List<int64>(); }
    void use(Item w_arg) { take(w_arg); }
    void visit() { Item w_child = this?.e_item; useChild(w_child); }
}
void take(Item w_arg) {}
void useChild(Item w_arg) { print(w_arg?.v_id ?? -1); }
void listArg(List<int64> w_items) {}
void generic<T : object>(T w_item) {}
"""
GOOD = MODEL + """void main() {
    Box s_box = new Box();
    Item w_arg = s_box.e_item;
    w_arg?.v_id = 42;
    s_box.visit();
    s_box.use(w_arg);
    generic<Item>(w_arg);
    List<int64> w_list = s_box.e_items;
    listArg(w_list);
    List<weak Item> s_seen = new List<weak Item>();
    s_seen.add(w_arg);
    s_box.e_item = null;
    print(s_seen.count());
}
"""
NATIVE = """extern "C" void change(c_inout int64 v_num);
record Row { int64 v_id; }
void main() {
    Channel<Row> s_ch = new Channel<Row>(1, 65536);
    final Row v_row = Row(1);
    unsafe { change(v_row.v_id); }
    print(v_row.v_id);
}
"""
POINTER = "C pointer argument requires a matching non-null local"
EMBED = "embedded argument"
SUCCESS = """extern "C" void change(c_inout int64 v_num);
extern "C" int64 inspect(c_in int64 v_num);
void main() {
    final int64 v_fixed = 41;
    int64 v_num = v_fixed;
    unsafe { change(v_num); print(inspect(v_fixed)); }
    print(v_num);
}
"""


def negatives():
    yield "record", NATIVE, POINTER
    yield "mutable record", NATIVE.replace("final Row", "Row"), POINTER
    for name, body in [
        ("class field", "Box s_box = new Box(); change(s_box.v_id);"),
        ("index", "List<int64> s_ids = new List<int64>(); s_ids.add(1); change(s_ids[0]);"),
        ("wrong type", "bool v_flag = true; change(v_flag);"),
    ]:
        model = "class Box { int64 v_id; }\n" if name == "class field" else ""
        yield name, model + NATIVE.replace("change(v_row.v_id);", body), POINTER
    for name, statement in [("reassign", "v_row = Row(3);"),
                            ("write", "v_row.v_id = 3;")]:
        yield name, NATIVE.replace("unsafe { change(v_row.v_id); }", statement), "cannot modify final"
    yield "named external", NATIVE.replace("change(v_row.v_id)", "change(v_num = v_row.v_id)"), "does not accept named arguments"
    yield "private", MODEL.replace("e_item;", "_e_item;").replace(".e_item =", "._e_item =").replace(
        "useChild(w_child);", "take(this?._e_item);") + "void main() {}\n", EMBED
    yield "static", MODEL + """class Store { static Item s_item = new Item(); }
void main() { take(Store.s_item); }
""", "strong argument"
    for expr in ["1", "v_row.v_id + 1", "(v_row.v_id)"]:
        yield expr, NATIVE.replace("change(v_row.v_id)", f"change({expr})"), POINTER
    yield "final local", SUCCESS.replace("change(v_num)", "change(v_fixed)"), "cannot modify final"
    yield "read temporary", SUCCESS.replace("inspect(v_fixed)", "inspect(41)"), POINTER
    for name, call, message in [
        ("strong", "Item s_owner = new Item(); take(s_owner);", "strong argument"),
        ("ordinary", "take(s_box.e_item);", EMBED),
        ("method", "s_box.use(s_box.e_item);", EMBED),
        ("optional", "Box w_box = s_box; take(w_box?.e_item);", EMBED),
        ("generic", "generic<Item>(s_box.e_item);", EMBED),
        ("list", "listArg(s_box.e_items);", EMBED),
        ("collection", "List<weak Item> s_list = new List<weak Item>(); s_list.add(s_box.e_item);", EMBED),
        ("callable", "Action v_f = take; v_f(s_box.e_item);", EMBED),
        ("constructor", "Sink s_sink = new Sink(s_box.e_item);", EMBED),
    ]:
        declarations = {"callable": "alias Action = void Function(weak Item);\n",
                        "constructor": "class Sink { constructor(Item w_item) {} }\n"}
        yield name, MODEL + declarations.get(name, "") + "void main() {\n    Box s_box = new Box();\n    " + call + "\n}\n", message


def editor(app, compiler, src):
    from native_analysis_tests import _server, _edit, test_uri
    uri = test_uri(src)
    with _server(compiler, app, None) as client:
        _edit(client, uri, 1, PREFIX + GOOD)
        _edit(client, uri, 2, PREFIX + NATIVE, POINTER, "v_id); }")
        _edit(client, uri, 3, PREFIX + GOOD)


def projects(root, compiler, quick):
    invoke(root, compiler, "create", "cli", "nav")
    app = root / "nav"
    src = app / "src/nav/main.meo"
    (app / "provider.h").write_text(HEADER, encoding="utf8")
    with (app / "meo.toml").open("a", encoding="utf8") as f:
        f.write('\n[native]\nsource = "provider.h"\n')

    def publish(body, expected):
        src.write_text(PREFIX + body, encoding="utf8")
        invoke(app, compiler, "check")
        for flags in [(), ("--debug",)]:
            invoke(app, compiler, "build", *flags)
        if invoke(app, compiler, "run").stdout.strip() != expected:
            raise RuntimeError("unexpected project output")
        prior = PublishedProject(app, compiler, app / "build" / ("nav" + compiler.suffix))
        prior.verify(expected)
        return prior

    prior = publish(GOOD, "42\n0")
    valid = root / "valid.meo"
    valid.write_text(PREFIX.split("\n", 1)[1] + GOOD, encoding="utf8")
    output = root / "case.c"
    invoke(root, compiler, "--emit-c", valid, output)
    published_c = output.read_bytes()
    if not published_c:
        raise RuntimeError("missing emitted C")
    failures = []
    for name, body, error in negatives():
        if quick and name not in ("record", "ordinary", "method"):
            continue
        src.write_text(PREFIX + body, encoding="utf8")
        prior.reject(name, error, 8 if name == "record" else None)
        raw = root / f"case{len(failures)}.meo"
        raw.write_text(PREFIX.split("\n", 1)[1] + body, encoding="utf8")
        failures.append(raw)
        result = invoke(root, compiler, "--emit-c", raw, output, status=1)
        if error not in result.stderr or output.read_bytes() != published_c:
            raise RuntimeError((name, result))
        stale = invoke(app, compiler, "run", status=1)
        if stale.stdout.strip() or error not in stale.stderr:
            raise RuntimeError(stale)
    prior.verify("42\n0")
    publish(SUCCESS, "41\n42")
    if not quick:
        editor(app, compiler, src)
        audit_allocations(root, compiler, valid, "42\n0")
        audit_compiler_cleanup(root, compiler, valid, *failures)
    print("PASS explicit weak arguments, native locals, rollback and recovery", len(failures))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--quick", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-arguments-") as tmp:
        projects(Path(tmp), args.compiler.resolve(strict=True), args.quick)
