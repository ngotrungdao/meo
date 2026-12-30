"""Checks for fresh class copies, including bounded allocation-failure sweeps."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys

from phase11_baseline import check, ledger, run

ROOT = Path(__file__).resolve().parents[2]
DATA = """class Data { int64 v_n; }
void main() { Data s_a = new Data(); %s }
"""

REJECT = [
    (DATA % "Data s_b = new Data.copy();", "one positional local"),
    (DATA % "Data s_b = new Data.copy(s_a, s_a);", "one positional local"),
    (DATA % "Data s_b = new Data.copy(w_data = s_a);", "one positional local"),
    (DATA % "Data w_a = s_a; Data s_b = new Data.copy(w_a);", "weak copy requires"),
    (DATA % "Data s_b = new Data.copy(null);", "weak local of class"),
    (DATA % "Data s_b = new Data.copy(s_b);", "weak local of class"),
    (DATA % "Data s_b = s_a;", "expected 'new'"),
    (DATA % "Data s_b = new Data(); s_b = s_a;", "cannot reassign strong owner"),
    ("class Other {} " + DATA % "Other s_b = new Other.copy(s_a);", "weak local of class"),
    ("class Other {} " + DATA % "Other s_b = new Data.copy(s_a);", "match"),
    (DATA % "Data s_b = new Data.copy(s_a) ?? new Data();", "explicit w_"),
    ("class Other {} " + DATA % "Data w_a; Data s_b = new Data.copy(w_a) ?? new Other();",
     "weak copy fallback must be 'new Data()'"),
    (DATA % "Data w_a; Data s_b = new Data.copy(w_a) ?? new Data(1);",
     "weak copy fallback must be 'new Data()'"),
    ("""class Data { constructor(int64 v_n) {} }
void main() { Data w_a; Data s_b = new Data.copy(w_a) ?? new Data(); }""",
     "no-argument constructor"),
    ("""class Node { Node e_next; }
void main() { Node s_a = new Node(); Node w_source_s_b = s_a; Node s_b = new Node.copy(w_source_s_b) ?? new Node(); }""", "recursive embedded"),
]

for decl, field in [
    ("alias Action = void Function();", "Action e_callback;"),
    ("alias Action = void Function();", "Action v_callback;"),
    ("", "Task<void> e_task;"),
    ("", "Isolate<void> e_worker;"),
    ('extern "C" void release(c_inout uint8 v_p);', "NativeResource<release> e_owner;"),
    ("class Item {}", "List<embed Item> e_items;"),
]:
    REJECT.append((decl + " class Inner { " + field + """ } class Outer { Inner e_child; }
void main() { Outer s_a = new Outer(); Outer w_source_s_b = s_a; Outer s_b = new Outer.copy(w_source_s_b) ?? new Outer(); }""",
                   "cannot duplicate field"))

GENERIC_CLASS_COPY = """import std.console { print };
class Box<T : value> {
    T v_item;
    string v_label;
    constructor(T v_item, string v_label) { this.v_item = v_item; this.v_label = v_label; }
}
void main() {
    Box<int64> s_a = new Box<int64>(42, "original");
    Box<int64> w_source_s_b = s_a; Box<int64> s_b = new Box<int64>.copy(w_source_s_b) ?? new Box<int64>(0, "");
    s_a.v_item = 7;
    s_a.v_label = "changed";
    print(s_b.v_item);
    print(s_b.v_label);
}
"""

INHERITED_GENERIC_COPY = """import std.console { print };
class Base<T : value> {
    T v_item;
    string v_label;
}
class Child extends Base<int64> {
    string v_extra;
}
void main() {
    Child s_a = new Child();
    s_a.v_item = 10;
    s_a.v_label = "base";
    s_a.v_extra = "child";
    Child w_source_s_b = s_a; Child s_b = new Child.copy(w_source_s_b) ?? new Child();
    s_a.v_item = 99;
    s_a.v_label = "changed";
    s_a.v_extra = "changed";
    print(s_b.v_item);
    print(s_b.v_label);
    print(s_b.v_extra);
}
"""

CONSTRUCTOR_WEAK_COPY = """import std.console { print };
class Data {
    int64 v_value;
    constructor() { this.v_value = 5; }
}
void main() {
    Data s_owner = new Data();
    s_owner.v_value = 42;
    Data w_live = s_owner;
    Data s_live = new Data.copy(w_live) ?? new Data();
    print(s_live.v_value);
    Data w_gone;
    Data s_fallback = new Data.copy(w_gone) ?? new Data();
    print(s_fallback.v_value);
}
"""

GENERIC_HIERARCHY_COPY = """import std.console { print };

interface Scorer<T : object> { int64 score(T w_item); }
interface Describer { string describe(); }

class Note {
    int64 v_number;
    string v_label;
    constructor(int64 v_number) { this.v_number = v_number; this.v_label = `n:${v_number}`; }
}

class Base<T : object> implements Describer {
    T e_item;
    string v_tag;
    constructor(int64 v_n) {
        this.e_item = new T(v_n);
        this.v_tag = `base:${v_n}`;
    }
    virtual string describe() { return this?.v_tag ?? "gone"; }
    virtual int64 score(T w_item) { return (w_item?.v_number ?? -1) + 10; }
}

class Middle<T : object> extends Base<T> implements Scorer<T> {
    constructor(int64 v_n) { super(v_n); }
    override string describe() { return this?.v_tag ?? "gone"; }
    override int64 score(T w_item) { return (w_item?.v_number ?? -1) + 20; }
}

class Leaf<T : object> extends Middle<T> {
    constructor(int64 v_n) { super(v_n); }
    override string describe() { return `leaf:${this?.e_item?.v_label ?? "?"}:${this?.v_tag ?? "?"}`; }
}

class NoteLeaf extends Leaf<Note> {
    constructor(int64 v_n) { super(v_n); }
    override string describe() { return `note-leaf:${this?.e_item?.v_label ?? "?"}`; }
    override int64 score(Note w_item) { return (w_item?.v_number ?? -1) + 30; }
}

int64 read_score<T : object>(Scorer<T> w_scorer, T w_item) {
    return w_scorer?.score(w_item) ?? -2;
}

void main() {
    Note s_note = new Note(7);
    Note w_note = s_note;
    NoteLeaf s_leaf = new NoteLeaf(5);
    Leaf<Note> w_leaf = s_leaf;
    Base<Note> w_base = s_leaf;
    Middle<Note> w_mid = s_leaf;
    Scorer<Note> w_score = s_leaf;
    Describer w_desc = s_leaf;
    print(s_leaf.describe());
    print(w_leaf?.describe() ?? "expired");
    print(w_base?.describe() ?? "expired");
    print(w_desc?.describe() ?? "expired");
    print(w_score?.score(w_note) ?? -1);
    print(read_score<Note>(w_score, w_note));
    print(w_mid?.score(w_note) ?? -1);
    print(s_leaf.e_item?.v_label ?? "missing");
    NoteLeaf w_source_s_copy = s_leaf; NoteLeaf s_copy = new NoteLeaf.copy(w_source_s_copy) ?? new NoteLeaf(0);
    Describer w_copy_desc = s_copy;
    Scorer<Note> w_copy_score = s_copy;
    print(w_copy_desc?.describe() ?? "expired-copy");
    print(w_copy_score?.score(w_note) ?? -1);
    s_leaf.e_item?.v_number = 99;
    s_leaf.e_item?.v_label = "changed-item";
    s_leaf.v_tag = "changed-base";
    print(s_copy.e_item?.v_label ?? "missing-copy");
    print(s_copy.v_tag);
    print(s_leaf.e_item?.v_label ?? "missing-source");
}
"""

NESTED = """import std.console { print };
class Label { string v_text; constructor(string v_text) { this.v_text = v_text; } }
class Part { Label e_label; string? v_note; }
class Data {
    Part e_first;
    Part e_absent;
    Data w_self;
    Map<string, int64> e_values;
    List<string> e_empty;
    bool v_enabled;
}
void main() {
    Data s_a = new Data();
    s_a.e_first = new Part();
    s_a.e_first?.e_label = new Label("one");
    s_a.e_first?.v_note = "hello";
    s_a.v_enabled = true;
    s_a.w_self = s_a;
    s_a.e_values = new Map<string, int64>();
    s_a.e_values?.insert("key", 12);
    s_a.e_empty = new List<string>();
    Data w_source_s_b = s_a; Data s_b = new Data.copy(w_source_s_b) ?? new Data();
    s_a.e_values?.clear();
    s_a.e_first = null;
    s_a.v_enabled = false;
    print(s_b.e_first?.v_note ?? "missing");
    print(s_b.e_absent == null);
    print(s_b.w_self?.v_enabled ?? true);
    print(s_b.v_enabled);
    print(s_b.e_values?.count() ?? -1);
    print(s_b.e_empty?.count() ?? -1);
    Data w_source_s_c = s_b; Data s_c = new Data.copy(w_source_s_c) ?? new Data();
    print(s_c.e_first?.e_label?.v_text ?? "missing");
}
"""

UNWIND = """import std.console { print };
exception Stop {}
class Data { string v_text; Data w_parent; }
void main() {
    Data s_a = new Data();
    s_a.v_text = "source";
    s_a.w_parent = s_a;
    Data w_seen;
    try {
        Data w_source_s_b = s_a; Data s_b = new Data.copy(w_source_s_b) ?? new Data();
        w_seen = s_b;
        throw Stop();
    } catch {
        print(w_seen == null);
        print(s_a.v_text);
    }
}
"""

STATIC_FIELDS = """import std.console { print };
class Counter {
    static int64 v_reads = 3;
    static string v_label = "global";
    int64 v_item;
}
void main() {
    Counter s_a = new Counter();
    s_a.v_item = 7;
    Counter.v_reads = 11;
    Counter.v_label = "changed";
    Counter w_source_s_b = s_a; Counter s_b = new Counter.copy(w_source_s_b) ?? new Counter();
    Counter.v_reads = 29;
    Counter.v_label = "later";
    print(s_b.v_item);
    print(Counter.v_reads);
    print(Counter.v_label);
}
"""

DEEP = """import std.console { print };
class Group {
    Map<string, embed List<embed Set<string>>> e_groups;
    List<weak Set<string>> e_views;
}
void main() {
    Group s_a = new Group();
    s_a.e_groups = new Map<string, embed List<embed Set<string>>>();
    s_a.e_groups?.insert("group", new List<embed Set<string>>());
    s_a.e_groups?.["group"]?.add(new Set<string>());
    Set<string> w_tags = s_a.e_groups?.["group"]?.[0];
    w_tags?.add("red");
    s_a.e_views = new List<weak Set<string>>();
    s_a.e_views?.add(w_tags);
    Group w_source_s_b = s_a; Group s_b = new Group.copy(w_source_s_b) ?? new Group();
    Set<string> w_copy = s_b.e_groups?.["group"]?.[0];
    print(w_copy?.contains("red") ?? false);
    w_copy?.add("green");
    print(s_b.e_groups?.["group"]?.[0]?.count() ?? -1);
    print(s_a.e_groups?.["group"]?.[0]?.count() ?? -1);
    print(s_b.e_views?.[0]?.contains("green") ?? false);
    s_a.e_groups?.clear();
    print(w_tags == null && w_copy != null);
    print(s_b.e_views?.count() ?? -1);
    print(s_b.e_groups?.["group"]?.[0]?.count() ?? -1);
}
"""

NULLABLE_STRINGS = """import std.console { print };
class Data { string? v_text; }
void main() {
    Data s_a = new Data();
    Data w_source_s_b = s_a; Data s_b = new Data.copy(w_source_s_b) ?? new Data();
    print(s_b.v_text == null);
    s_a.v_text = "set";
    Data w_source_s_c = s_a; Data s_c = new Data.copy(w_source_s_c) ?? new Data();
    s_a.v_text = null;
    Data w_source_s_d = s_a; Data s_d = new Data.copy(w_source_s_d) ?? new Data();
    print(s_c.v_text ?? "missing");
    print(s_d.v_text == null);
}
"""

WEAK_COPY = """import std.console { print };
class Item { int64 v_value; }
void inspect(Item w_source) {
    Item s_from_param = new Item.copy(w_source) ?? new Item();
    print(s_from_param.v_value);
}
void main() {
    Item s_owner = new Item();
    s_owner.v_value = 42;
    Item w_observed = s_owner;
    Item s_live = new Item.copy(w_observed) ?? new Item();
    s_owner.v_value = 7;
    print(s_live.v_value);
    print(w_observed?.v_value ?? -1);
    inspect(w_observed);
    Item w_empty;
    Item s_default = new Item.copy(w_empty) ?? new Item();
    print(s_default.v_value);
    inspect(w_empty);
    Item w_expired = w_observed;
    { Item s_temporary = new Item(); s_temporary.v_value = 9; w_expired = s_temporary; }
    Item s_fallback = new Item.copy(w_expired) ?? new Item();
    print(s_fallback.v_value);
}
"""


def audit_failures(exe, folder, expected, attempts):
    """Inject every allocation failure, once and persistently."""
    allowed = re.compile(
        r"(?m)^MEO (?:.*allocation failed|weak handle acquisition failed|"
        r"exception storage failed)$|OutOfMemoryException"
    )
    for failure in range(1, attempts + 1):
        for mode in ("single", "repeat"):
            result = subprocess.run([str(exe), str(failure), mode], cwd=folder,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    text=True, timeout=30)
            if not re.search(r"(?m)^peak \d+ final 0$", result.stderr):
                raise RuntimeError(
                    f"allocation failure {failure} ({mode}) left tracked bytes:\n"
                    f"{result.stdout}{result.stderr}"
                )
            if result.returncode == 0:
                if result.stdout.strip() != expected:
                    raise RuntimeError(
                        f"allocation failure {failure} ({mode}) changed output:\n"
                        f"{result.stdout}{result.stderr}"
                    )
            elif result.returncode != 1 or not allowed.search(result.stderr):
                raise RuntimeError(
                    f"unexpected allocation failure {failure} ({mode}) result "
                    f"{result.returncode}:\n{result.stdout}{result.stderr}"
                )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--save", type=Path, required=True)
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    tool = args.compiler.resolve()
    folder = args.save.resolve()
    folder.mkdir(parents=True)
    os.environ.update(TEMP=str(folder), TMP=str(folder), TMPDIR=str(folder))
    cc = ["/usr/bin/clang", "-pthread"]
    if sys.platform == "win32":
        bin_dir = tool.parent / "llvm/bin"
        cc = [bin_dir / "clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(tool.parent / "mingw"), "--ld-path=" + str(bin_dir / "ld.lld.exe"),
              "-rtlib=libgcc", "-static"]
    if args.sanitize:
        cc += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-g"]
        os.environ["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
    src, dst = folder / "main.meo", folder / "program.c"
    cli = [tool, "--emit-c", src, dst]
    for label, body, expected in [
        ("example", (ROOT / "examples/100_class_copy/main.meo").read_text(),
         "Original\n100\n1\n2\n100\ntrue\nV8\n250"),
        ("nested", NESTED, "hello\ntrue\nfalse\ntrue\n1\n0\none"),
        ("unwind", UNWIND, "true\nsource"),
        ("static_fields", STATIC_FIELDS, "7\n29\nlater"),
        ("deep", DEEP, "true\n2\n1\nfalse\ntrue\n0\n2"),
        ("nullable_strings", NULLABLE_STRINGS, "true\nset\ntrue"),
        ("weak_copy", WEAK_COPY, "42\n7\n7\n0\n0\n0"),
        ("generic_class_copy", GENERIC_CLASS_COPY, "42\noriginal"),
        ("inherited_generic_copy", INHERITED_GENERIC_COPY, "10\nbase\nchild"),
        ("constructor_weak_copy", CONSTRUCTOR_WEAK_COPY, "42\n5"),
        ("generic_hierarchy_copy", GENERIC_HIERARCHY_COPY,
         "note-leaf:n:5\nnote-leaf:n:5\nnote-leaf:n:5\nnote-leaf:n:5\n37\n37\n37\n"
         "n:5\nnote-leaf:n:5\n37\nn:5\nbase:5\nchanged-item"),
    ]:
        src.write_text(body)
        run(cli, folder)
        exe = folder / (label + ".exe")
        run([*cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
             "-DMEO_REPORT_LIVE_BYTES", "-I", folder, ROOT / "tests/fixtures/allocation_probe.c",
             "-lm", "-o", exe], folder)
        report = ledger(exe, folder, expected, ["count"])
        audit_failures(exe, folder, expected, report["attempts"])
        print("PASS", label, report, "with allocation failure sweeps", flush=True)

    saved = dst.read_bytes()
    for body, error in REJECT:
        src.write_text(body)
        p, _ = run(cli, folder, 1)
        check(error in p.stderr and dst.read_bytes() == saved, (body, error, p.stderr))
    print("PASS", len(REJECT), "rejections and preserved output")
    if args.probe:
        for body, status in [(DATA % "Data s_b = new Data.copy(s_a);", 1),
                             (DATA % "Data w_a = s_a; Data s_b = new Data.copy(w_a) ?? new Data();", 0),
                             (DATA % "Data w_a = s_a; Data s_b = new Data.copy(w_a);", 1),
                             (DATA % "Data s_b = new Data.copy(s_a) ?? new Data();", 1)]:
            src.write_text(body)
            run([args.probe.resolve(), "--check", src], folder, status)
        print("PASS check-only cleanup")

    # A module-qualified class literally named copy must remain constructible.
    for module, body in [("models", "module models; public class copy {} public class Car {}"),
                         ("app", """module app; import models; void main() {
    models.copy s_old = new models.copy();
    models.Car s_a = new models.Car();
    models.Car w_a = s_a;
    models.Car s_b = new models.Car.copy(w_a) ?? new models.Car();
}""")]:
        (folder / module).mkdir()
        (folder / module / "main.meo").write_text(body)
    run([tool, "--emit-c", folder / "app/main.meo", dst], folder)
    print("PASS qualified constructors")


if __name__ == "__main__":
    main()
