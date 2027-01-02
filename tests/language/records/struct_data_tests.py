"""Class ownership, record snapshots, migration diagnostics and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import tempfile

from tests.support.project import invoke
from tests.support.allocations import audit_allocations, audit_compiler_cleanup


COPIES = """import std.console { print };
class Manager {}
class Team {
    final int64 idValue;
    constructor(int64 idValue) { this.idValue = idValue; }
}
class Department extends Team {
    embed List<string> employees;
    embed Map<string, int64> idsChild;
    embed Set<string> rolesChild;
    embed Manager manager;
    weak Manager observerView;
    constructor() {
        super(42);
        this.employees = new List<string>();
        this.idsChild = new Map<string, int64>();
        this.rolesChild = new Set<string>();
        this.manager = new Manager();
        this.observerView = &this.manager;
    }
}
void main() {
    own Department aOwner = new Department();
    aOwner.employees?.add("Alice");
    aOwner.idsChild?.insert("Alice", 1);
    aOwner.rolesChild?.add("member");
    weak Department aView = &aOwner;
    own Department bOwner = new Department.copy(aView) ?? new Department();
    bOwner.employees?.add("Bob");
    bOwner.idsChild?.insert("Bob", 2);
    bOwner.rolesChild?.add("lead");
    print(aOwner.employees?.count() ?? 0);
    print(aOwner.idsChild?.count() ?? 0);
    print(aOwner.rolesChild?.count() ?? 0);
    print(bOwner.employees?.count() ?? 0);
    print(bOwner.idsChild?.["Bob"] ?? 0);
    print(bOwner.rolesChild?.contains("lead") ?? false);
    print(bOwner.idValue);
    print(bOwner.observerView != null);
    aOwner.manager = new Manager();
    print(bOwner.observerView == null && bOwner.manager != null);
}
"""
COPY_OUTPUT = "1\n1\n1\n2\n2\ntrue\n42\ntrue\ntrue"


VALUES = """import std.console { print };
class Point { int64 xValue; int64 yValue; }
bool offset(weak Point resultView, int64 xValue, int64 yValue, int64 deltaValue) {
    if (resultView == null) { return false; }
    int64 nextX = xValue + deltaValue;
    int64 nextY = yValue + deltaValue;
    resultView?.xValue = nextX;
    resultView?.yValue = nextY;
    return true;
}
exception Failed {}
class Bag<T : value> {
    embed List<T> itemsChild;
    constructor(bool failValue) {
        this.itemsChild = new List<T>();
        if (failValue) { throw Failed(); }
    }
}
class Holder {
    embed Bag<int64> bag;
    constructor() { this.bag = new Bag<int64>(false); }
    void add() { this?.bag?.itemsChild?.add(1); }
}
class Watch { static weak List<int64> itemsView; }
void suspended() {
    own Holder h = new Holder();
    Watch.itemsView = h.bag?.itemsChild;
    try { yield(); print("unexpected resume"); }
    finally { print(Watch.itemsView != null); }
}
void main() {
    weak Point resultView;
    {
        own Point resultOwner = new Point();
        resultView = &resultOwner;
        if (offset(resultView, 10, 20, 5)) {
            print(resultOwner.xValue);
            print(resultOwner.yValue);
        }
    }
    print(offset(resultView, 1, 2, 3));
    own Holder h = new Holder();
    h.add();
    print(h.bag?.itemsChild?.count() ?? 0);
    h.bag?.itemsChild?.add(2);
    print(h.bag?.itemsChild?.count() ?? 0);
    weak Bag<int64> oldView = &h.bag;
    try { h.bag = new Bag<int64>(true); }
    catch (Failed errorValue) { print(oldView?.itemsChild?.count() ?? 0); }
    h.bag = new Bag<int64>(false);
    print(oldView == null);
    { own Task<void> task = async { suspended(); }; yield(); }
    yield();
    print(Watch.itemsView == null);
}
"""
VALUE_OUTPUT = "15\n25\nfalse\n1\n2\n2\ntrue\ntrue\ntrue"


BATCHES = (TESTS / "concurrency/channels/runtime/channel_collections.meo").read_text(
    encoding="utf-8")
SNAPSHOT = """import std.console { print };
record Item { final int64 idValue; string textValue2; }
record Envelope { Item itemValue; embed List<Item> itemsChild; }
Envelope payload(int64 idValue) {
    Item itemValue = Item(idValue, "original");
    Envelope rowValue = Envelope(itemValue, new List<Item>());
    rowValue.itemsChild?.add(itemValue);
    return rowValue;
}
void main() {
    own Channel<Envelope> queue = new Channel<Envelope>(1, 65536);
    Sender<Envelope> outValue = queue.sender();
    Receiver<Envelope> inValue = queue.receiver();
    Envelope original = payload(5);
    outValue.send(original);
    original.itemValue.textValue2 = "changed";
    original.itemsChild?.clear();
    Envelope copyValue;
    ReceiveResult<Envelope> delivery1 = inValue.receive();
    if (delivery1.status == ChannelStatus.Received) { copyValue = delivery1.value; }
    print(copyValue.itemValue.textValue2);
    print(copyValue.itemValue.idValue);
    print(copyValue.itemsChild?.count() ?? 0);
}
"""

ADAPTER = """import std.console { print };
class Cache {
    embed List<embed Entry> entries;
    constructor() { this.entries = new List<embed Entry>(); }
}
class Entry {
    int64 idValue;
    constructor(int64 idValue) { this.idValue = idValue; }
}
class Box<Row : value> { Row itemValue; }
record Row { int64 idValue; }
void apply(weak Cache cacheView, Row rowValue) {
    cacheView?.entries?.add(new Entry(rowValue.idValue));
}
Row read(weak Entry entryView) { return Row(entryView?.idValue ?? 0); }
void main() {
    own Channel<Row> queue = new Channel<Row>(1, 64);
    Sender<Row> outValue = queue.sender();
    Receiver<Row> inValue = queue.receiver();
    own Box<int64> boxOwner = new Box<int64>();
    boxOwner.itemValue = 42;
    outValue.send(Row(boxOwner.itemValue));
    Row rowValue;
    ReceiveResult<Row> delivery2 = inValue.receive();
    if (delivery2.status == ChannelStatus.Received) { rowValue = delivery2.value; }
    own Cache cache = new Cache();
    weak Cache cacheView = &cache;
    apply(cacheView, rowValue);
    rowValue.idValue = 0;
    Row savedValue = read(cache.entries?.[0]);
    print(savedValue.idValue);
}
"""

REMOVED = "ordinary structs have been removed"
STORAGE = "only value or embedded collection elements"
BAD = [
    ("\nrecord Point { int64 nValue; }", "must be used by a channel"),
    ("\nrecord Point<T : value> { T nValue; }", "records cannot be generic"),
    ("\nrecord S { constructor() {} }", "records cannot declare custom constructors"),
    ("void endpoint(Sender<S> outValue) {}\nrecord S { embed List<S> itemsChild; }",
     "channel message nesting is recursive"),
    ("record S { int64 nValue; }\nvoid bad(Sender<S> outValue, weak Task<S> taskView) {}",
     "cannot be a task or isolate result"),
    ("record S { int64 nValue; }\nvoid bad(Sender<S> outValue, weak Isolate<S> worker) {}",
     "cannot be a task or isolate result"),
    ("record S { int64 nValue; }\nvoid bad(Sender<S> outValue, S rowValue) { "
     "own Task<void> task = async { outValue.send(rowValue); }; }", "cannot be captured"),
    ("alias Action = void Function();\nrecord S { Action actionValue; }", STORAGE),
    ("\nrecord S { Sender<int64> outValue; }", STORAGE),
    ("\nrecord S { void method() {} }", "records cannot declare methods"),
    ("\nrecord S { static string textValue2; }", "records cannot declare static"),
    ("\nrecord S { int64 _n; }", "record fields must be public"),
    ("\nrecord S { final int64 nValue = 1; }", "cannot have declaration initializers"),
    ("class Employee {}\nrecord S { weak Employee employee; }", "no weak references"),
    ("class Employee {}\nrecord S { embed Employee employeeChild; }", STORAGE),
    ("class Employee {}\nrecord S { own Employee employeeOwner; }", "own requires a local or static root"),
    ("class Employee {}\nrecord S { embed Map<weak Employee, string> index; }", STORAGE),
    ("class Employee {}\nrecord S { embed Set<embed Employee> entries; }", STORAGE),
    ("class Employee {}\nrecord S { embed List<weak Employee> refsChild; }", STORAGE),
    ("class Employee {}\nrecord S { embed Map<string, embed Employee> refsChild; }", STORAGE),
    ("class Employee {}\nrecord S { embed Set<weak Employee> refsChild; }", STORAGE),
    ("class Employee {}\nrecord S { embed List<embed Map<string, weak Employee>> refsChild; }", STORAGE),
    ("class Employee {}\nrecord S { embed Map<embed Employee, int64> index; }", STORAGE),
    ("class Employee {}\nrecord S { embed Map<int64, embed Set<embed Employee>> refsChild; }", STORAGE),
    ("class Employee {}\nrecord S { embed List<embed Map<weak Employee, int64>> index; }", STORAGE),
    # Make S a valid message independently. Every rejection must identify
    # the storage site, even when the generic class is never instantiated.
    *[("record S { int64 nValue; } void endpoint(Sender<S> outValue) {}\n" + declaration,
       "cannot be stored in a class") for declaration in (
        "class Holder { S s; }",
        "class Holder { final S _s; }",
        "class Holder { static S s; }",
        "class Holder { embed List<S> entries; }",
        "class Holder { weak Map<S, int64> entriesView; }",
        "class Holder { embed Set<S> entries; }",
        "class Holder { static own Map<string, S> entriesOwner = new Map<string, S>(); }",
        "class Holder { embed Map<string, embed List<S>> nestedChild; }",
        "class Holder { embed List<embed Map<S, string>> nestedChild; }",
        "class Holder<T : value> { S savedValue; }",
        "class Holder<T : value> { S firstValue;\n S secondValue; }",
        "class Holder<T : value> { static weak List<S> entriesView; }",
        "class Holder<T : value> { embed Map<T, embed List<S>> nestedChild; }",
    )],
    *[("record S { int64 nValue; } void endpoint(Sender<S> outValue) {} S row() { return S(1); }\n"
       + declaration, "cannot be used inside a class") for declaration in (
        "class Holder { constructor(S rowValue) {} }",
        "class Holder { constructor(Receiver<S> rx) { rx.tryReceive(); } }",
        "class Holder { ChannelStatus poll(Receiver<S> rx) { return rx.tryReceive().status; } }",
        "class Holder<T : value> { void poll(Receiver<S> rx) { rx.receive(); } } "
        "void use(weak Holder<int64> hView) {}",
        "class Holder { void apply(S rowValue) {} }",
        "class Holder { void apply(weak List<S> rowsView) {} }",
        "class Holder { static S snapshot() { return S(1); } }",
        "class Holder { void use() { S rowValue; } }",
        "class Holder { static void use() { own Map<S, int64> rowsOwner = new Map<S, int64>(); } }",
        "class Holder { int64 use() { return S(1).nValue; } }",
        "class Holder { int64 use() { return row().nValue; } }",
        "class Holder { int64 idValue = row().nValue; }",
        "class Holder { static int64 idValue = row().nValue; }",
        "class Holder { void apply<T : value>(T idValue, S rowValue) {} }",
        "class Holder<T : value> { void apply(S rowValue) {} } void use(weak Holder<int64> hView) {}",
    )],
    *[("record S { int64 nValue; } alias Read = int64 Function(); class Holder { embed Read readChild; constructor() { this.readChild.create(() { return 0; }); } }\n"
       f"void install(Sender<S> outValue, weak Holder hView, weak {collection} rowsView) {{ "
       "hView?.readChild.create(() { return rowsView?.count() ?? 0; }); }",
       "cannot be captured") for collection in (
        "List<S>", "Set<S>", "Map<S, string>", "Map<string, embed List<S>>",
    )],

    ("\nstruct Point { int64 nValue; }", REMOVED),
    ("\npublic struct Point { int64 nValue; }", REMOVED),
    ("\nstruct Point<T : value> { T nValue; }", REMOVED),
    ("\npublic struct S<T : value> { void invalid() {} }", REMOVED),
    ("\nstruct S { invalid syntax", REMOVED),
    ("class Point { final int64 nValue = 1; }\n"
     "void bad() { own Point pointOwner = new Point(); pointOwner.nValue = 2; }", "final"),
    ("class Point {}\nclass Bad { own Point childOwner; }", "own requires a local or static root"),
]


def project(root, compiler):
    invoke(root, compiler, "create", "cli", "records")
    app = root / "records"
    source = app / "src/records/main.meo"
    binary = app / "build" / ("records" + compiler.suffix)
    prefix = "module records;\n"
    for program, expected in ((VALUES, VALUE_OUTPUT), (BATCHES, "snapshot\ntrue\ntrue"),
                              (SNAPSHOT, "original\n5\n1"), (ADAPTER, "42"), (COPIES, COPY_OUTPUT)):
        source.write_text(prefix + program, encoding="utf-8")
        invoke(app, compiler, "check")
        invoke(app, compiler, "build")
        result = invoke(app, compiler, "run")
        if result.stdout.strip() != expected:
            raise RuntimeError(result)
        invoke(app, compiler, "build", "--debug")
        debug = invoke(app, binary.parent / "debug" / binary.name)
        if debug.stdout.strip() != expected:
            raise RuntimeError(debug)

    saved = binary.read_bytes()
    wire = app / "src/wire"
    wire.mkdir()
    (wire / "wire.meo").write_text(
        "module wire; public record Packet { int64 idValue; } "
        "void endpoint(Sender<Packet> outValue) {}\n", encoding="utf-8")
    imported = [
        ("import wire as api;\nclass Holder<T : value> { embed Map<T, embed List<api.Packet>> rows; }",
         "cannot be stored in a class"),
        ("import wire { Packet };\nclass Holder<T : value> { static Packet savedValue; }",
         "cannot be stored in a class"),
    ]
    for bad, reason in BAD + imported:
        source.write_text(prefix + bad + "\nvoid main() {}\n", encoding="utf-8")
        for command in ("check", "build"):
            error = invoke(app, compiler, command, status=1).stderr
            first = re.search(r"main\.meo:(\d+):([^\n]*)", error)
            if not first or first[1] != "3" or reason not in first[2]:
                raise RuntimeError((bad, command, reason, error))
        if binary.read_bytes() != saved:
            raise RuntimeError("rejection changed the published executable")
    if invoke(app, binary).stdout.strip() != COPY_OUTPUT:
        raise RuntimeError("last good project no longer runs")
    print("PASS class projects, channel records, debug, release and rollback", len(BAD) + len(imported), flush=True)


def allocations(root, compiler):
    source = root / "values.meo"
    source.write_text(VALUES, encoding="utf-8")
    audit_allocations(root, compiler, source, VALUE_OUTPUT, sweep=False)
    source = root / "snapshot.meo"
    source.write_text(SNAPSHOT, encoding="utf-8")
    audit_allocations(root, compiler, source, "original\n5\n1")
    source = root / "copies.meo"
    source.write_text(COPIES, encoding="utf-8")
    audit_allocations(root, compiler, source, COPY_OUTPUT)


# More live objects than validation buckets forces collisions in each registry.
REGISTRY = """import std.console { print };
class Item { int64 idValue; }
void main() {
    own List<embed Item> rowsOwner = new List<embed Item>();
    own Map<weak Item, int64> indexOwner = new Map<weak Item, int64>();
    int64 iValue = 0;
    while (iValue < 257) {
        rowsOwner.add(new Item());
        weak Item row = &rowsOwner[iValue];
        row?.idValue = iValue;
        indexOwner.insert(row, iValue);
        iValue = iValue + 1;
    }
    weak Item last = &rowsOwner[256];
    print(indexOwner.count());
    print(indexOwner[last] == 256);
    rowsOwner.clear();
    print(last == null && indexOwner.count() == 0);
}
"""
REGISTRY_OUTPUT = "257\ntrue\ntrue"


def registry(root, compiler):
    invoke(root, compiler, "create", "cli", "registry")
    app = root / "registry"
    source = app / "src/registry/main.meo"
    source.write_text("module registry;\n" + REGISTRY, encoding="utf-8")
    invoke(app, compiler, "build")
    result = invoke(app, compiler, "run")
    if result.stdout.strip() != REGISTRY_OUTPUT:
        raise RuntimeError(result)
    source = root / "registry.meo"
    source.write_text(REGISTRY, encoding="utf-8")
    audit_allocations(root, compiler, source, REGISTRY_OUTPUT, sweep=False)


def compiler_cleanup(root, compiler):
    good = root / "records.meo"
    good.write_text(VALUES, encoding="utf-8")
    invalid = []
    for index, (bad, _) in enumerate(BAD):
        source = root / f"bad-{index}.meo"
        source.write_text(bad + "\nvoid main() {}\n", encoding="utf-8")
        invalid.append(source)
    audit_compiler_cleanup(root, compiler, good, *invalid)


if __name__ == "__main__":
    checks = (project, allocations, registry, compiler_cleanup)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=[check.__name__ for check in checks])
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-structs-") as work:
        for check in checks:
            if not args.only or check.__name__ == args.only:
                check(Path(work).resolve(), args.compiler.resolve(strict=True))
