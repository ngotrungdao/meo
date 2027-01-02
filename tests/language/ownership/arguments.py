"""Check ordinary argument ownership and borrowed native locals through a CLI project."""
from pathlib import Path
import sys

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import tempfile

from tests.support.project import invoke
from tests.support.allocations import audit_allocations, audit_compiler_cleanup
from tests.support.rollback import PublishedProject


HEADER = """#include <stdint.h>
static void change(int64_t *p) { *p += 1; }
static int64_t inspect(const int64_t *p) { return *p; }
"""
PREFIX = """module nav;
import std.console { print };
"""
MODEL = """class Item { int64 idValue; }
class Box {
    embed Item itemChild;
    embed List<int64> itemsChild;
    constructor() { this.itemChild = new Item(); this.itemsChild = new List<int64>(); }
    void use(weak Item arg) { take(arg); }
    void visit() { weak Item childView = this?.itemChild; useChild(childView); }
}
void take(weak Item arg) {}
void useChild(weak Item arg) { print(arg?.idValue ?? -1); }
void listArg(weak List<int64> itemsView) {}
void generic<T : object>(weak T itemView) {}
"""
GOOD = MODEL + """void main() {
    own Box boxOwner = new Box();
    weak Item arg = &boxOwner.itemChild;
    arg?.idValue = 42;
    boxOwner.visit();
    weak Box boxView = &boxOwner;
    take(boxView?.itemChild);
    boxOwner.use(arg);
    generic<Item>(arg);
    weak List<int64> listView = &boxOwner.itemsChild;
    listArg(listView);
    own List<weak Item> seenOwner = new List<weak Item>();
    seenOwner.add(arg);
    boxOwner.itemChild = new Item();
    print(seenOwner.count());
}
"""
NATIVE = """extern "C" void change(c_inout int64 num);
record Row { int64 idValue; }
void main() {
    own Channel<Row> ch = new Channel<Row>(1, 65536);
    final Row rowValue = Row(1);
    unsafe { change(rowValue.idValue); }
    print(rowValue.idValue);
}
"""
POINTER = "C pointer argument requires a matching non-null local"
EMBED = "embedded argument"
SUCCESS = """extern "C" void change(c_inout int64 num);
extern "C" int64 inspect(c_in int64 num);
void main() {
    final int64 fixed = 41;
    int64 num = fixed;
    unsafe { change(num); print(inspect(fixed)); }
    print(num);
}
"""


def negatives():
    yield "record", NATIVE, POINTER
    yield "mutable record", NATIVE.replace("final Row", "Row"), POINTER
    for name, body in [
        ("class field", "own Box boxOwner = new Box(); change(boxOwner.idValue);"),
        ("index", "own List<int64> idsOwner = new List<int64>(); idsOwner.add(1); change(idsOwner[0]);"),
        ("wrong type", "bool flagValue = true; change(flagValue);"),
    ]:
        model = "class Box { int64 idValue; }\n" if name == "class field" else ""
        yield name, model + NATIVE.replace("change(rowValue.idValue);", body), POINTER
    for name, statement in [("reassign", "rowValue = Row(3);"),
                            ("write", "rowValue.idValue = 3;")]:
        yield name, NATIVE.replace("unsafe { change(rowValue.idValue); }", statement), "cannot modify final"
    yield "named external", NATIVE.replace("change(rowValue.idValue)", "change(num = rowValue.idValue)"), "does not accept named arguments"
    yield "private", MODEL.replace("itemChild", "_item").replace(
        "useChild(childView);", "take(&this?._item);") + "void main() {}\n", "'&' requires"
    yield "static", MODEL + """class Store { static own Item itemOwner = new Item(); }
void main() { take(Store.itemOwner); }
""", "strong argument"
    for expr in ["1", "rowValue.idValue + 1", "(rowValue.idValue)"]:
        yield expr, NATIVE.replace("change(rowValue.idValue)", f"change({expr})"), POINTER
    yield "final local", SUCCESS.replace("change(num)", "change(fixed)"), "cannot modify final"
    yield "read temporary", SUCCESS.replace("inspect(fixed)", "inspect(41)"), POINTER
    for name, call, message in [
        ("strong", "own Item ownerData = new Item(); take(ownerData);", "strong argument"),
        ("ordinary", "take(boxOwner.itemChild);", EMBED),
        ("method", "boxOwner.use(boxOwner.itemChild);", EMBED),
        ("optional", "weak Box boxView = &boxOwner; take(&boxView?.itemChild);", "'&' requires"),
        ("generic", "generic<Item>(boxOwner.itemChild);", EMBED),
        ("list", "listArg(boxOwner.itemsChild);", EMBED),
        ("collection", "own List<weak Item> listOwner = new List<weak Item>(); listOwner.add(boxOwner.itemChild);", EMBED),
        ("callable", "Action f = take; f(boxOwner.itemChild);", EMBED),
        ("constructor", "own Sink sinkOwner = new Sink(boxOwner.itemChild);", EMBED),
    ]:
        declarations = {"callable": "alias Action = void Function(weak Item);\n",
                        "constructor": "class Sink { constructor(weak Item itemView) {} }\n"}
        yield name, MODEL + declarations.get(name, "") + "void main() {\n    own Box boxOwner = new Box();\n    " + call + "\n}\n", message


def editor(app, compiler, src):
    from tests.interop.providers.native_analysis_tests import _server, _edit, test_uri
    uri = test_uri(src)
    with _server(compiler, app, None) as client:
        _edit(client, uri, 1, PREFIX + GOOD)
        _edit(client, uri, 2, PREFIX + NATIVE, POINTER, "idValue); }")
        _edit(client, uri, 3, PREFIX + GOOD)


def projects(root, compiler, quick):
    invoke(root, compiler, "create", "cli", "nav")
    app = root / "nav"
    src = app / "src/nav/main.meo"
    (app / "provider.h").write_text(HEADER, encoding="utf8")
    with (app / "meo.toml").open("a", encoding="utf8") as f:
        f.write('\n[native]\nsource = "provider.h"\n')

    def publish(program, output):
        return PublishedProject.publish(app, compiler, src, PREFIX + program, output)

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
