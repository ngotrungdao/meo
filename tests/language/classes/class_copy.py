"""Checks for fresh class copies, including bounded allocation-failure sweeps."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

from tests.support.allocations import audit_failures
import argparse
import os
import sys

from tests.support.allocations import check, ledger, run

ROOT = TESTS.parent
DATA = """class Data { int64 nValue; }
void main() { own Data aOwner = new Data(); %s }
"""

REJECT = [
    (DATA % "own Data bOwner = new Data.copy();", "one positional local"),
    (DATA % "own Data bOwner = new Data.copy(aOwner, aOwner);", "one positional local"),
    (DATA % "own Data bOwner = new Data.copy(dataView = aOwner);", "one positional local"),
    (DATA % "weak Data aView = &aOwner; own Data bOwner = new Data.copy(aView);", "weak copy requires"),
    (DATA % "own Data bOwner = new Data.copy(null);", "weak local of class"),
    (DATA % "own Data bOwner = new Data.copy(bOwner);", "weak local of class"),
    (DATA % "own Data bOwner = aOwner;", "expected 'new'"),
    (DATA % "own Data bOwner = new Data(); bOwner = aOwner;", "cannot reassign strong owner"),
    ("class Other {} " + DATA % "own Other bOwner = new Other.copy(aOwner);", "weak local of class"),
    ("class Other {} " + DATA % "own Other bOwner = new Data.copy(aOwner);", "match"),
    (DATA % "own Data bOwner = new Data.copy(aOwner) ?? new Data();", "explicit weak local"),
    ("class Other {} " + DATA % "weak Data aView; own Data bOwner = new Data.copy(aView) ?? new Other();",
     "weak copy fallback must be 'new Data()'"),
    (DATA % "weak Data aView; own Data bOwner = new Data.copy(aView) ?? new Data(1);",
     "weak copy fallback must be 'new Data()'"),
    ("""class Data { constructor(int64 nValue) {} }
void main() { weak Data aView; own Data bOwner = new Data.copy(aView) ?? new Data(); }""",
     "no-argument constructor"),
    ("""class Node { embed Node nextChild = new Node(); }
void main() { own Node aOwner = new Node(); weak Node source_s_b = &aOwner; own Node bOwner = new Node.copy(source_s_b) ?? new Node(); }""", "requires an embedded ownership cycle"),
]

for decl, field in [
    ("alias Action = void Function();", "embed Action callbackChild; constructor() { this.callbackChild.create(() {}); }"),
    ("alias Action = void Function();", "Action callback;"),
    ("", "embed Task<void> taskChild = async {};"),
    ("", "embed Isolate<void> workerChild = isolate {};"),
    ('extern "C" void release(c_inout uint8 p);', "embed NativeResource<release> owner;"),
    ("class Item {}", "embed List<embed Item> itemsChild = new List<embed Item>();"),
]:
    REJECT.append((decl + " class Inner { " + field + """ } class Outer { embed Inner childData = new Inner(); }
void main() { own Outer aOwner = new Outer(); weak Outer source_s_b = &aOwner; own Outer bOwner = new Outer.copy(source_s_b) ?? new Outer(); }""",
                   "isolate creation is not allowed in constructors" if "Isolate<" in field else
                   "cannot duplicate field"))

GENERIC_CLASS_COPY = """import std.console { print };
class Box<T : value> {
    T itemValue;
    string labelValue;
    constructor(T itemValue, string labelValue) { this.itemValue = itemValue; this.labelValue = labelValue; }
}
void main() {
    own Box<int64> aOwner = new Box<int64>(42, "original");
    weak Box<int64> source_s_b = &aOwner; own Box<int64> bOwner = new Box<int64>.copy(source_s_b) ?? new Box<int64>(0, "");
    aOwner.itemValue = 7;
    aOwner.labelValue = "changed";
    print(bOwner.itemValue);
    print(bOwner.labelValue);
}
"""

INHERITED_GENERIC_COPY = """import std.console { print };
class Base<T : value> {
    T itemValue;
    string labelValue;
}
class Child extends Base<int64> {
    string extraValue;
}
void main() {
    own Child aOwner = new Child();
    aOwner.itemValue = 10;
    aOwner.labelValue = "base";
    aOwner.extraValue = "child";
    weak Child source_s_b = &aOwner; own Child bOwner = new Child.copy(source_s_b) ?? new Child();
    aOwner.itemValue = 99;
    aOwner.labelValue = "changed";
    aOwner.extraValue = "changed";
    print(bOwner.itemValue);
    print(bOwner.labelValue);
    print(bOwner.extraValue);
}
"""

CONSTRUCTOR_WEAK_COPY = """import std.console { print };
class Data {
    int64 valueData;
    constructor() { this.valueData = 5; }
}
void main() {
    own Data ownerData = new Data();
    ownerData.valueData = 42;
    weak Data liveView = &ownerData;
    own Data liveOwner = new Data.copy(liveView) ?? new Data();
    print(liveOwner.valueData);
    weak Data goneView;
    own Data fallbackOwner = new Data.copy(goneView) ?? new Data();
    print(fallbackOwner.valueData);
}
"""

GENERIC_HIERARCHY_COPY = """import std.console { print };

interface Scorer<T : object> { int64 score(weak T itemView); }
interface Describer { string describe(); }

class Note {
    int64 numberValue;
    string labelValue;
    constructor(int64 numberValue) { this.numberValue = numberValue; this.labelValue = `n:${numberValue}`; }
}

class Base<T : object> implements Describer {
    embed T itemChild;
    string tagValue;
    constructor(int64 nValue) {
        this.itemChild = new T(nValue);
        this.tagValue = `base:${nValue}`;
    }
    virtual string describe() { return this?.tagValue ?? "gone"; }
    virtual int64 score(weak T itemView) { return (itemView?.numberValue ?? -1) + 10; }
}

class Middle<T : object> extends Base<T> implements Scorer<T> {
    constructor(int64 nValue) { super(nValue); }
    override string describe() { return this?.tagValue ?? "gone"; }
    override int64 score(weak T itemView) { return (itemView?.numberValue ?? -1) + 20; }
}

class Leaf<T : object> extends Middle<T> {
    constructor(int64 nValue) { super(nValue); }
    override string describe() { return `leaf:${this?.itemChild?.labelValue ?? "?"}:${this?.tagValue ?? "?"}`; }
}

class NoteLeaf extends Leaf<Note> {
    constructor(int64 nValue) { super(nValue); }
    override string describe() { return `note-leaf:${this?.itemChild?.labelValue ?? "?"}`; }
    override int64 score(weak Note itemView) { return (itemView?.numberValue ?? -1) + 30; }
}

int64 read_score<T : object>(weak Scorer<T> scorer, weak T itemView) {
    return scorer?.score(itemView) ?? -2;
}

void main() {
    own Note noteOwner = new Note(7);
    weak Note noteView = &noteOwner;
    own NoteLeaf leafOwner = new NoteLeaf(5);
    weak Leaf<Note> leafView = &leafOwner;
    weak Base<Note> baseView = &leafOwner;
    weak Middle<Note> midView = &leafOwner;
    weak Scorer<Note> scoreView = &leafOwner;
    weak Describer desc = &leafOwner;
    print(leafOwner.describe());
    print(leafView?.describe() ?? "expired");
    print(baseView?.describe() ?? "expired");
    print(desc?.describe() ?? "expired");
    print(scoreView?.score(noteView) ?? -1);
    print(read_score<Note>(scoreView, noteView));
    print(midView?.score(noteView) ?? -1);
    print(leafOwner.itemChild?.labelValue ?? "missing");
    weak NoteLeaf source_s_copy = &leafOwner; own NoteLeaf copyOwner = new NoteLeaf.copy(source_s_copy) ?? new NoteLeaf(0);
    weak Describer copy_desc = &copyOwner;
    weak Scorer<Note> copy_score = &copyOwner;
    print(copy_desc?.describe() ?? "expired-copy");
    print(copy_score?.score(noteView) ?? -1);
    leafOwner.itemChild?.numberValue = 99;
    leafOwner.itemChild?.labelValue = "changed-item";
    leafOwner.tagValue = "changed-base";
    print(copyOwner.itemChild?.labelValue ?? "missing-copy");
    print(copyOwner.tagValue);
    print(leafOwner.itemChild?.labelValue ?? "missing-source");
}
"""

NESTED = """import std.console { print };
class Label { string textValue2; constructor(string textValue2) { this.textValue2 = textValue2; } }
class Part { embed Label label = new Label(""); string noteValue; }
class Data {
    embed Part firstChild = new Part();
    embed Part secondChild = new Part();
    weak Data self;
    embed Map<string, int64> valuesChild = new Map<string, int64>();
    embed List<string> emptyChild = new List<string>();
    bool enabled;
}
void main() {
    own Data aOwner = new Data();
    aOwner.firstChild?.label = new Label("one");
    aOwner.firstChild?.noteValue = "hello";
    aOwner.enabled = true;
    aOwner.self = &aOwner;
    aOwner.valuesChild?.insert("key", 12);
    weak Data source_s_b = &aOwner; own Data bOwner = new Data.copy(source_s_b) ?? new Data();
    aOwner.valuesChild?.clear();
    aOwner.firstChild = new Part();
    aOwner.enabled = false;
    print(bOwner.firstChild?.noteValue ?? "missing");
    print((bOwner.secondChild?.noteValue ?? "missing") == "");
    print(bOwner.self?.enabled ?? true);
    print(bOwner.enabled);
    print(bOwner.valuesChild?.count() ?? -1);
    print(bOwner.emptyChild?.count() ?? -1);
    weak Data source_s_c = &bOwner; own Data cOwner = new Data.copy(source_s_c) ?? new Data();
    print(cOwner.firstChild?.label?.textValue2 ?? "missing");
}
"""

UNWIND = """import std.console { print };
exception Stop {}
class Data { string textValue2; weak Data parentView; }
void main() {
    own Data aOwner = new Data();
    aOwner.textValue2 = "source";
    aOwner.parentView = &aOwner;
    weak Data seenView;
    try {
        weak Data source_s_b = &aOwner; own Data bOwner = new Data.copy(source_s_b) ?? new Data();
        seenView = &bOwner;
        throw Stop();
    } catch {
        print(seenView == null);
        print(aOwner.textValue2);
    }
}
"""

STATIC_FIELDS = """import std.console { print };
class Counter {
    static int64 reads = 3;
    static string labelValue = "global";
    int64 itemValue;
}
void main() {
    own Counter aOwner = new Counter();
    aOwner.itemValue = 7;
    Counter.reads = 11;
    Counter.labelValue = "changed";
    weak Counter source_s_b = &aOwner; own Counter bOwner = new Counter.copy(source_s_b) ?? new Counter();
    Counter.reads = 29;
    Counter.labelValue = "later";
    print(bOwner.itemValue);
    print(Counter.reads);
    print(Counter.labelValue);
}
"""

DEEP = """import std.console { print };
class Group {
    embed Map<string, embed List<embed Set<string>>> groups = new Map<string, embed List<embed Set<string>>>();
    embed List<weak Set<string>> views = new List<weak Set<string>>();
}
void main() {
    own Group aOwner = new Group();
    aOwner.groups?.insert("group", new List<embed Set<string>>());
    aOwner.groups?.["group"]?.add(new Set<string>());
    weak Set<string> tagsView = aOwner.groups?.["group"]?.[0];
    tagsView?.add("red");
    aOwner.views?.add(tagsView);
    weak Group source_s_b = &aOwner; own Group bOwner = new Group.copy(source_s_b) ?? new Group();
    weak Set<string> copyView = bOwner.groups?.["group"]?.[0];
    print(copyView?.contains("red") ?? false);
    copyView?.add("green");
    print(bOwner.groups?.["group"]?.[0]?.count() ?? -1);
    print(aOwner.groups?.["group"]?.[0]?.count() ?? -1);
    print(bOwner.views?.[0]?.contains("green") ?? false);
    aOwner.groups?.clear();
    print(tagsView == null && copyView != null);
    print(bOwner.views?.count() ?? -1);
    print(bOwner.groups?.["group"]?.[0]?.count() ?? -1);
}
"""

NULLABLE_STRINGS = """import std.console { print };
class Data { string textValue2; }
void main() {
    own Data aOwner = new Data();
    weak Data source_s_b = &aOwner; own Data bOwner = new Data.copy(source_s_b) ?? new Data();
    print(bOwner.textValue2 == "");
    aOwner.textValue2 = "set";
    weak Data source_s_c = &aOwner; own Data cOwner = new Data.copy(source_s_c) ?? new Data();
    aOwner.textValue2 = "";
    weak Data source_s_d = &aOwner; own Data dOwner = new Data.copy(source_s_d) ?? new Data();
    print(cOwner.textValue2);
    print(dOwner.textValue2 == "");
}
"""

WEAK_COPY = """import std.console { print };
class Item { int64 valueData; }
void inspect(weak Item sourceView) {
    own Item from_param = new Item.copy(sourceView) ?? new Item();
    print(from_param.valueData);
}
void main() {
    own Item ownerData = new Item();
    ownerData.valueData = 42;
    weak Item observed = &ownerData;
    own Item liveOwner = new Item.copy(observed) ?? new Item();
    ownerData.valueData = 7;
    print(liveOwner.valueData);
    print(observed?.valueData ?? -1);
    inspect(observed);
    weak Item emptyView;
    own Item defaultOwner = new Item.copy(emptyView) ?? new Item();
    print(defaultOwner.valueData);
    inspect(emptyView);
    weak Item expiredView = observed;
    { own Item temporary = new Item(); temporary.valueData = 9; expiredView = &temporary; }
    own Item fallbackOwner = new Item.copy(expiredView) ?? new Item();
    print(fallbackOwner.valueData);
}
"""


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
             "-DMEO_REPORT_LIVE_BYTES", "-I", folder, ROOT / "tests/memory/allocations/providers/allocation_probe.c",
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
        for body, status in [(DATA % "own Data bOwner = new Data.copy(aOwner);", 1),
                             (DATA % "weak Data aView = &aOwner; own Data bOwner = new Data.copy(aView) ?? new Data();", 0),
                             (DATA % "weak Data aView = &aOwner; own Data bOwner = new Data.copy(aView);", 1),
                             (DATA % "own Data bOwner = new Data.copy(aOwner) ?? new Data();", 1)]:
            src.write_text(body)
            run([args.probe.resolve(), "--check", src], folder, status)
        print("PASS check-only cleanup")

    # Qualified constructors and the reserved copy qualifier can coexist.
    for module, body in [("models", "module models; public class Original {} public class Car {}"),
                         ("app", """module app; import models; void main() {
    own models.Original old = new models.Original();
    own models.Car aOwner = new models.Car();
    weak models.Car aView = &aOwner;
    own models.Car bOwner = new models.Car.copy(aView) ?? new models.Car();
}""")]:
        (folder / module).mkdir()
        (folder / module / "main.meo").write_text(body)
    run([tool, "--emit-c", folder / "app/main.meo", dst], folder)
    print("PASS qualified constructors")


if __name__ == "__main__":
    main()
