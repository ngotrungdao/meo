"""Phase 30.3. Native destruction effects and lexical unsafe boundaries."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.interop.resources.permanent_fields import FIELDS, HERE, allocations
from tests.support.allocations import audit_compiler_cleanup

BASE = FIELDS.replace('extern "C" c_owned', 'extern "C" atomic_safe c_owned') + """
alias Reader = int64 Function();
class Tree { embed List<embed Tree> children = new List<embed Tree>(); embed Parent parent = new Parent(); }
class Child extends Parent {}
class Plain {}
class Holder extends Plain {
    embed NativeResource<field_drop> itemChild;
    constructor() { unsafe { this.itemChild = new NativeResource(field_open(2), field_drop); } }
}
class Slot { embed Plain valueChild = new Plain(); }
void discardAll(weak List<embed Box> itemsView) { itemsView?.clear(); }
"""
SAFE = BASE.replace('extern "C" void field_drop', 'extern "C" atomic_safe void field_drop')
BODY = """
void main() {
    own Box boxOwner = new Box(1);
    own Parent parentOwner = new Parent();
    parentOwner.box = new Box(2);
    own List<embed Box> items = new List<embed Box>();
    weak List<embed Box> itemsView = &items;
    items.add(new Box(3));
    own Map<string, embed Box> map = new Map<string, embed Box>();
    map.insert("a", new Box(4));
    atomic {
        boxOwner.close();
        parentOwner.box = new Box(5);
        parentOwner.box?.close();
        items.replaceAt(0, new Box(6));
        discardAll(itemsView);
        map.replace("a", new Box(8));
        map.remove("a");
        own Box local = new Box(9);
    }
    try { atomic { own Box fail = new Box(7); } }
    catch (Failed errorValue) { unsafe { verify(field_drops() == 9, 20); } }
    unsafe { verify(field_opens() == 9 && field_drops() == 9, 24); }
}
"""
READ = """
bool opened(const weak NativeResource<field_drop> itemView) { return itemView?.isOpen() ?? false; }
void main() {
    own Box boxOwner = new Box(1);
    own List<weak Box> refs = new List<weak Box>();
    weak Box boxView = &boxOwner;
    refs.add(boxView);
    atomic {
        own Plain emptyOwner = new Plain();
        verify(boxOwner.itemChild.isOpen(), 21);
        refs.removeAt(0);
    }
    unsafe {
        own NativeResource itemOwner = new NativeResource(field_open(2), field_drop);
        atomic { verify(itemOwner.isOpen() && !opened(null), 23); }
        verify(field_opens() == 2, 22);
        print(field_drops());
    }
}
"""
SETUP = """
void main() {
    own Box boxOwner = new Box(1);
    own Parent parentOwner = new Parent();
    parentOwner.box = new Box(2);
    own List<embed Box> items = new List<embed Box>();
    weak List<embed Box> itemsView = &items;
    items.add(new Box(3));
    own Map<string, embed Box> map = new Map<string, embed Box>();
    map.insert("a", new Box(4));
"""
CASES = [
    "boxOwner.itemChild.close();", "boxOwner.close();", "parentOwner.box?.close();",
    "parentOwner.box = new Box(1);", "items.removeAt(0);", "items.clear();",
    "items.replaceAt(0, new Box(1));", "discardAll(itemsView);",
    'map.remove("a");', 'map.replace("a", new Box(1));', "map.clear();",
    "own Tree tree = new Tree();", "own Child childOwner = new Child();",
    "unsafe { own NativeResource itemOwner = new NativeResource(field_open(1), field_drop); }",
]


def invalid():
    yield SAFE + READ.replace("!opened(null)", "opened(itemOwner)"), "strong argument"
    for call in CASES:
        yield BASE + SETUP + "    atomic { " + call + " }\n}\n", "atomic"
    yield SAFE.replace("atomic_safe c_owned", "c_owned") + """
void main() { atomic { unsafe { own NativeResource handle = new NativeResource(field_open(1), field_drop); } } }
""", "atomic_safe"
    yield BASE + """
void main() {
    own Slot slotOwner = new Slot();
    slotOwner.valueChild = new Holder();
    atomic { slotOwner.valueChild = new Plain(); }
}
""", "atomic_safe"
    yield BASE + """
void main() {
    own List<embed Plain> listOwner = new List<embed Plain>();
    listOwner.add(new Holder());
    atomic { listOwner.removeAt(0); }
}
""", "atomic_safe"
    yield BASE + SETUP + "string textValue2 = boxOwner.itemChild.copyUtf8Z(1); }", "unsafe block"
    yield BASE + """
void main() {
    unsafe {
        own Task<void> job = async {
            NativePtr p;
            own NativeBuffer bOwner = new NativeBuffer(1);
            p.copyToBuffer(bOwner, 0, 0, 1, 1);
        };
    }
}
""", "unsafe block"
    yield BASE + """
void view(const weak NativeResource<field_drop> itemView) {
    own NativeView viewOwner =
        new NativeView(itemView, 0, 1);
}
void main() {}
""", "unsafe block"
    provider = """
extern "C" atomic_safe NativePtr start(c_callback_int64 postValue, NativePtr contextValue, c_callback_done done);
extern "C" atomic_safe void stop(NativePtr handleValue);
void handler(int64 valueData) {}
void main() { atomic { unsafe { own NativeCallback events = new NativeCallback(start, stop, handler); } } }
"""
    for signature in ("NativePtr start", "void stop"):
        yield provider.replace("atomic_safe " + signature, signature), "atomic_safe"
    yield provider.replace("atomic { unsafe {", "unsafe { own Task<void> job = async {").replace(
        "handler); } }", "handler); }; }"), "unsafe block"
    for start in ("own Reader fnOwner = () { return ", "own Task<void> job = async { ",
                  "own Isolate<void> job = isolate { "):
        yield BASE + "void main() { unsafe { " + start + "field_opens(); }; } }", "unsafe block"
    yield BASE + "void f(const weak NativeBuffer bView) { unsafe { bView[0] = 1; } } void main() {}", "read-only"
    yield BASE + SETUP + "unsafe { boxOwner = new Box(3); } }", "strong owner"
    yield BASE + SETUP + "unsafe { final int64 nValue = 1; nValue = 2; } }", "final"


def project(root, c):
    invoke(root, c, "create", "cli", "fields")
    app = root / "fields"
    src = app / "src/fields/main.meo"
    exe = app / "build" / ("fields" + c.suffix)
    shutil.copyfile(HERE / "provider.c", app / "provider.c")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.c"\n')
    src.write_text("module fields;\nvoid main() { unsafe { own NativeBuffer bOwner = new NativeBuffer(1); bOwner[1] = 1; } }",
                   encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for image in (exe, exe.parent / "debug" / exe.name):
        failure = invoke(app, image, status=1)
        if "index out of bounds" not in failure.stderr:
            raise RuntimeError(failure)
    for program, expected in [(SAFE + BODY, ""), (BASE + READ, "0")]:
        src.write_text("module fields;\n" + program, encoding="utf-8")
        invoke(app, c, "check")
        invoke(app, c, "build")
        invoke(app, c, "build", "--debug")
        for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
            p = invoke(app, *args)
            if p.stdout.strip() != expected:
                raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    for i, (program, message) in enumerate(invalid(), 1):
        src.write_text("module fields;\n" + program, encoding="utf-8")
        site = "new NativeView(itemView, 0, 1)"
        line = program[:program.index(site)].count("\n") + 2 if site in program else None
        published.reject(i, message, line)
    published.verify("0")
    print("PASS native destruction, unsafe boundaries and rollback", i, flush=True)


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
            allocations(root, c, case=(SAFE + BODY, 9))
            valid = root / "good.native.meo"
            valid.write_text(SAFE + BODY, encoding="utf-8")
            bad = []
            for i, (program, _) in enumerate(invalid()):
                path = root / f"reject{i}.native.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, valid, *bad)
