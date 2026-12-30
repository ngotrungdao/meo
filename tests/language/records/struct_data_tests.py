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
    final int64 v_id;
    constructor(int64 v_id) { this.v_id = v_id; }
}
class Department extends Team {
    List<string> e_employees;
    Map<string, int64> e_ids;
    Set<string> e_roles;
    Manager e_manager;
    Manager w_observer;
    constructor() {
        super(42);
        this.e_employees = new List<string>();
        this.e_ids = new Map<string, int64>();
        this.e_roles = new Set<string>();
        this.e_manager = new Manager();
        this.w_observer = this.e_manager;
    }
}
void main() {
    Department s_a = new Department();
    s_a.e_employees?.add("Alice");
    s_a.e_ids?.insert("Alice", 1);
    s_a.e_roles?.add("member");
    Department w_a = s_a;
    Department s_b = new Department.copy(w_a) ?? new Department();
    s_b.e_employees?.add("Bob");
    s_b.e_ids?.insert("Bob", 2);
    s_b.e_roles?.add("lead");
    print(s_a.e_employees?.count() ?? 0);
    print(s_a.e_ids?.count() ?? 0);
    print(s_a.e_roles?.count() ?? 0);
    print(s_b.e_employees?.count() ?? 0);
    print(s_b.e_ids?.["Bob"] ?? 0);
    print(s_b.e_roles?.contains("lead") ?? false);
    print(s_b.v_id);
    print(s_b.w_observer != null);
    s_a.e_manager = null;
    print(s_b.w_observer == null && s_b.e_manager != null);
}
"""
COPY_OUTPUT = "1\n1\n1\n2\n2\ntrue\n42\ntrue\ntrue"


VALUES = """import std.console { print };
class Point { int64 v_x; int64 v_y; }
bool offset(Point w_result, int64 v_x, int64 v_y, int64 v_delta) {
    if (w_result == null) { return false; }
    int64 v_nextX = v_x + v_delta;
    int64 v_nextY = v_y + v_delta;
    w_result?.v_x = v_nextX;
    w_result?.v_y = v_nextY;
    return true;
}
exception Failed {}
class Bag<T : value> {
    List<T> e_items;
    constructor(bool v_fail) {
        this.e_items = new List<T>();
        if (v_fail) { throw Failed(); }
    }
}
class Holder {
    Bag<int64> e_bag;
    constructor() { this.e_bag = new Bag<int64>(false); }
    void add() { this?.e_bag?.e_items?.add(1); }
}
class Watch { static List<int64> w_items; }
void suspended() {
    Holder s_h = new Holder();
    Watch.w_items = s_h.e_bag?.e_items;
    try { yield(); print("unexpected resume"); }
    finally { print(Watch.w_items != null); }
}
void main() {
    Point w_result;
    {
        Point s_result = new Point();
        w_result = s_result;
        if (offset(w_result, 10, 20, 5)) {
            print(s_result.v_x);
            print(s_result.v_y);
        }
    }
    print(offset(w_result, 1, 2, 3));
    Holder s_h = new Holder();
    s_h.add();
    print(s_h.e_bag?.e_items?.count() ?? 0);
    s_h.e_bag?.e_items?.add(2);
    print(s_h.e_bag?.e_items?.count() ?? 0);
    Bag<int64> w_old = s_h.e_bag;
    try { s_h.e_bag = new Bag<int64>(true); }
    catch (Failed v_error) { print(w_old?.e_items?.count() ?? 0); }
    s_h.e_bag = new Bag<int64>(false);
    print(w_old == null);
    { Task<void> s_task = async { suspended(); }; yield(); }
    yield();
    print(Watch.w_items == null);
}
"""
VALUE_OUTPUT = "15\n25\nfalse\n1\n2\n2\ntrue\ntrue\ntrue"


BATCHES = (TESTS / "concurrency/channels/runtime/channel_collections.meo").read_text(
    encoding="utf-8")
SNAPSHOT = """import std.console { print };
record Item { final int64 v_id; string v_text; }
record Envelope { Item v_item; List<Item> e_items; }
Envelope payload(int64 v_id) {
    Item v_item = Item(v_id, "original");
    Envelope v_row = Envelope(v_item, new List<Item>());
    v_row.e_items?.add(v_item);
    return v_row;
}
void main() {
    Channel<Envelope> s_queue = new Channel<Envelope>(1, 65536);
    Sender<Envelope> v_out = s_queue.sender();
    Receiver<Envelope> v_in = s_queue.receiver();
    Envelope v_original = payload(5);
    v_out.send(v_original);
    v_original.v_item.v_text = "changed";
    v_original.e_items?.clear();
    Envelope v_copy;
    ReceiveResult<Envelope> v_delivery1 = v_in.receive();
    if (v_delivery1.status == ChannelStatus.Received) { v_copy = v_delivery1.value; }
    print(v_copy.v_item.v_text);
    print(v_copy.v_item.v_id);
    print(v_copy.e_items?.count() ?? 0);
}
"""

ADAPTER = """import std.console { print };
class Cache {
    List<embed Entry> e_entries;
    constructor() { this.e_entries = new List<embed Entry>(); }
}
class Entry {
    int64 v_id;
    constructor(int64 v_id) { this.v_id = v_id; }
}
class Box<Row : value> { Row v_item; }
record Row { int64 v_id; }
void apply(Cache w_cache, Row v_row) {
    w_cache?.e_entries?.add(new Entry(v_row.v_id));
}
Row read(Entry w_entry) { return Row(w_entry?.v_id ?? 0); }
void main() {
    Channel<Row> s_queue = new Channel<Row>(1, 64);
    Sender<Row> v_out = s_queue.sender();
    Receiver<Row> v_in = s_queue.receiver();
    Box<int64> s_box = new Box<int64>();
    s_box.v_item = 42;
    v_out.send(Row(s_box.v_item));
    Row v_row;
    ReceiveResult<Row> v_delivery2 = v_in.receive();
    if (v_delivery2.status == ChannelStatus.Received) { v_row = v_delivery2.value; }
    Cache s_cache = new Cache();
    Cache w_cache = s_cache;
    apply(w_cache, v_row);
    v_row.v_id = 0;
    Row v_saved = read(s_cache.e_entries?.[0]);
    print(v_saved.v_id);
}
"""

REMOVED = "ordinary structs have been removed"
STORAGE = "only value or embedded collection elements"
BAD = [
    ("\nrecord Point { int64 v_n; }", "must be used by a channel"),
    ("\nrecord Point<T : value> { T v_n; }", "records cannot be generic"),
    ("\nrecord S { constructor() {} }", "records cannot declare custom constructors"),
    ("void endpoint(Sender<S> v_out) {}\nrecord S { List<S> e_items; }",
     "channel message nesting is recursive"),
    ("record S { int64 v_n; }\nvoid bad(Sender<S> v_out, Task<S> w_task) {}",
     "cannot be a task or isolate result"),
    ("record S { int64 v_n; }\nvoid bad(Sender<S> v_out, Isolate<S> w_worker) {}",
     "cannot be a task or isolate result"),
    ("record S { int64 v_n; }\nvoid bad(Sender<S> v_out, S v_row) { "
     "Task<void> s_task = async { v_out.send(v_row); }; }", "cannot be captured"),
    ("alias Action = void Function();\nrecord S { Action v_action; }", STORAGE),
    ("\nrecord S { Sender<int64> v_out; }", STORAGE),
    ("\nrecord S { void method() {} }", "records cannot declare methods"),
    ("\nrecord S { static string v_text; }", "records cannot declare static"),
    ("\nrecord S { int64 _v_n; }", "record fields must be public"),
    ("\nrecord S { final int64 v_n = 1; }", "cannot have declaration initializers"),
    ("class Employee {}\nrecord S { Employee w_employee; }", "no weak references"),
    ("class Employee {}\nrecord S { Employee e_employee; }", STORAGE),
    ("class Employee {}\nrecord S { Employee s_employee; }", "requires w_ or e_"),
    ("class Employee {}\nrecord S { Map<weak Employee, string> e_index; }", STORAGE),
    ("class Employee {}\nrecord S { Set<embed Employee> e_entries; }", STORAGE),
    ("class Employee {}\nrecord S { List<weak Employee> e_refs; }", STORAGE),
    ("class Employee {}\nrecord S { Map<string, embed Employee> e_refs; }", STORAGE),
    ("class Employee {}\nrecord S { Set<weak Employee> e_refs; }", STORAGE),
    ("class Employee {}\nrecord S { List<embed Map<string, weak Employee>> e_refs; }", STORAGE),
    ("class Employee {}\nrecord S { Map<embed Employee, int64> e_index; }", STORAGE),
    ("class Employee {}\nrecord S { Map<int64, embed Set<embed Employee>> e_refs; }", STORAGE),
    ("class Employee {}\nrecord S { List<embed Map<weak Employee, int64>> e_index; }", STORAGE),
    # Make S a valid message independently. Every rejection must identify
    # the storage site, even when the generic class is never instantiated.
    *[("record S { int64 v_n; } void endpoint(Sender<S> v_out) {}\n" + declaration,
       "cannot be stored in a class") for declaration in (
        "class Holder { S v_s; }",
        "class Holder { final S? _v_s; }",
        "class Holder { static S? v_s; }",
        "class Holder { List<S> e_entries; }",
        "class Holder { Map<S, int64> w_entries; }",
        "class Holder { Set<S> e_entries; }",
        "class Holder { static Map<string, S> s_entries = new Map<string, S>(); }",
        "class Holder { Map<string, embed List<S?>> e_nested; }",
        "class Holder { List<embed Map<S, string>> e_nested; }",
        "class Holder<T : value> { S v_saved; }",
        "class Holder<T : value> { S v_first;\n S v_second; }",
        "class Holder<T : value> { static List<S> w_entries; }",
        "class Holder<T : value> { Map<T, embed List<S>> e_nested; }",
    )],
    *[("record S { int64 v_n; } void endpoint(Sender<S> v_out) {} S row() { return S(1); }\n"
       + declaration, "cannot be used inside a class") for declaration in (
        "class Holder { constructor(S v_row) {} }",
        "class Holder { constructor(Receiver<S> v_rx) { v_rx.tryReceive(); } }",
        "class Holder { ChannelStatus poll(Receiver<S> v_rx) { return v_rx.tryReceive().status; } }",
        "class Holder<T : value> { void poll(Receiver<S> v_rx) { v_rx.receive(); } } "
        "void use(Holder<int64> w_h) {}",
        "class Holder { void apply(S v_row) {} }",
        "class Holder { void apply(List<S> w_rows) {} }",
        "class Holder { static S? snapshot() { return null; } }",
        "class Holder { void use() { S? v_row; } }",
        "class Holder { static void use() { Map<S, int64> s_rows = new Map<S, int64>(); } }",
        "class Holder { int64 use() { return S(1).v_n; } }",
        "class Holder { int64 use() { return row().v_n; } }",
        "class Holder { int64 v_id = row().v_n; }",
        "class Holder { static int64 v_id = row().v_n; }",
        "class Holder { void apply<T : value>(T v_id, S v_row) {} }",
        "class Holder<T : value> { void apply(S v_row) {} } void use(Holder<int64> w_h) {}",
    )],
    *[("record S { int64 v_n; } alias Read = int64 Function(); class Holder { Read e_read; }\n"
       f"void install(Sender<S> v_out, Holder w_h, {collection} w_rows) {{ "
       "w_h?.e_read.create(() { return w_rows?.count() ?? 0; }); }",
       "cannot be captured") for collection in (
        "List<S>", "Set<S>", "Map<S, string>", "Map<string, embed List<S?>>",
    )],

    ("\nstruct Point { int64 v_n; }", REMOVED),
    ("\npublic struct Point { int64 v_n; }", REMOVED),
    ("\nstruct Point<T : value> { T v_n; }", REMOVED),
    ("\npublic struct S<T : value> { void invalid() {} }", REMOVED),
    ("\nstruct S { invalid syntax", REMOVED),
    ("class Point { final int64 v_n = 1; }\n"
     "void bad() { Point s_point = new Point(); s_point.v_n = 2; }", "final"),
    ("class Point {}\nclass Bad { Point s_child; }", "requires w_ or e_"),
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
        "module wire; public record Packet { int64 v_id; } "
        "void endpoint(Sender<Packet> v_out) {}\n", encoding="utf-8")
    imported = [
        ("import wire as api;\nclass Holder<T : value> { Map<T, embed List<api.Packet>> e_rows; }",
         "cannot be stored in a class"),
        ("import wire { Packet };\nclass Holder<T : value> { static Packet? v_saved; }",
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
class Item { int64 v_id; }
void main() {
    List<embed Item> s_rows = new List<embed Item>();
    Map<weak Item, int64> s_index = new Map<weak Item, int64>();
    int64 v_i = 0;
    while (v_i < 257) {
        s_rows.add(new Item());
        Item w_row = s_rows[v_i];
        w_row?.v_id = v_i;
        s_index.insert(w_row, v_i);
        v_i = v_i + 1;
    }
    Item w_last = s_rows[256];
    print(s_index.count());
    print(s_index[w_last] == 256);
    s_rows.clear();
    print(w_last == null && s_index.count() == 0);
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
