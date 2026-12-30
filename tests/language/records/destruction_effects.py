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
class Tree { Tree e_next; Parent e_parent; }
class Child extends Parent {}
class Plain {}
class Holder extends Plain {
    NativeResource<field_drop> e_item;
    constructor() { unsafe { this.e_item = new NativeResource(field_open(2), field_drop); } }
}
class Slot { Plain e_value; }
void discardAll(List<embed Box> w_items) { w_items?.clear(); }
"""
SAFE = BASE.replace('extern "C" void field_drop', 'extern "C" atomic_safe void field_drop')
BODY = """
void main() {
    Box s_box = new Box(1);
    Parent s_parent = new Parent();
    s_parent.e_box = new Box(2);
    List<embed Box> s_items = new List<embed Box>();
    List<embed Box> w_items = s_items;
    s_items.add(new Box(3));
    Map<string, embed Box> s_map = new Map<string, embed Box>();
    s_map.insert("a", new Box(4));
    atomic {
        s_box.close();
        s_parent.e_box = new Box(5);
        s_parent.e_box = null;
        s_items.replaceAt(0, new Box(6));
        discardAll(w_items);
        s_map.replace("a", new Box(8));
        s_map.remove("a");
        Box s_local = new Box(9);
    }
    try { atomic { Box s_fail = new Box(7); } }
    catch (Failed v_error) { unsafe { verify(field_drops() == 9, 20); } }
    unsafe { verify(field_opens() == 9 && field_drops() == 9, 24); }
}
"""
READ = """
bool opened(const NativeResource<field_drop> w_item) { return w_item?.isOpen() ?? false; }
void main() {
    Box s_box = new Box(1);
    List<weak Box> s_refs = new List<weak Box>();
    Box w_box = s_box;
    s_refs.add(w_box);
    atomic {
        Plain s_empty = new Plain();
        verify(s_box.e_item.isOpen(), 21);
        s_refs.removeAt(0);
    }
    unsafe {
        NativeResource s_item = new NativeResource(field_open(2), field_drop);
        atomic { verify(s_item.isOpen() && !opened(null), 23); }
        verify(field_opens() == 2, 22);
        print(field_drops());
    }
}
"""
SETUP = """
void main() {
    Box s_box = new Box(1);
    Parent s_parent = new Parent();
    s_parent.e_box = new Box(2);
    List<embed Box> s_items = new List<embed Box>();
    List<embed Box> w_items = s_items;
    s_items.add(new Box(3));
    Map<string, embed Box> s_map = new Map<string, embed Box>();
    s_map.insert("a", new Box(4));
"""
CASES = [
    "s_box.e_item.close();", "s_box.close();", "s_parent.e_box = null;",
    "s_parent.e_box = new Box(1);", "s_items.removeAt(0);", "s_items.clear();",
    "s_items.replaceAt(0, new Box(1));", "discardAll(w_items);",
    's_map.remove("a");', 's_map.replace("a", new Box(1));', "s_map.clear();",
    "Tree s_tree = new Tree();", "Child s_child = new Child();",
    "unsafe { NativeResource s_item = new NativeResource(field_open(1), field_drop); }",
]


def invalid():
    yield SAFE + READ.replace("!opened(null)", "opened(s_item)"), "strong argument"
    for call in CASES:
        yield BASE + SETUP + "    atomic { " + call + " }\n}\n", "atomic"
    yield SAFE.replace("atomic_safe c_owned", "c_owned") + """
void main() { atomic { unsafe { NativeResource s_handle = new NativeResource(field_open(1), field_drop); } } }
""", "atomic_safe"
    yield BASE + """
void main() {
    Slot s_slot = new Slot();
    s_slot.e_value = new Holder();
    atomic { s_slot.e_value = null; }
}
""", "atomic_safe"
    yield BASE + """
void main() {
    List<embed Plain> s_list = new List<embed Plain>();
    s_list.add(new Holder());
    atomic { s_list.removeAt(0); }
}
""", "atomic_safe"
    yield BASE + SETUP + "string v_text = s_box.e_item.copyUtf8Z(1); }", "unsafe block"
    yield BASE + """
void main() {
    unsafe {
        Task<void> s_job = async {
            NativePtr v_p;
            NativeBuffer s_b = new NativeBuffer(1);
            v_p.copyToBuffer(s_b, 0, 0, 1, 1);
        };
    }
}
""", "unsafe block"
    yield BASE + """
void view(const NativeResource<field_drop> w_item) {
    NativeView s_view =
        new NativeView(w_item, 0, 1);
}
void main() {}
""", "unsafe block"
    provider = """
extern "C" atomic_safe NativePtr start(c_callback_int64 v_post, NativePtr v_context, c_callback_done v_done);
extern "C" atomic_safe void stop(NativePtr v_handle);
void handler(int64 v_value) {}
void main() { atomic { unsafe { NativeCallback s_events = new NativeCallback(start, stop, handler); } } }
"""
    for signature in ("NativePtr start", "void stop"):
        yield provider.replace("atomic_safe " + signature, signature), "atomic_safe"
    yield provider.replace("atomic { unsafe {", "unsafe { Task<void> s_job = async {").replace(
        "handler); } }", "handler); }; }"), "unsafe block"
    for start in ("Reader s_fn = () { return ", "Task<void> s_job = async { ",
                  "Isolate<void> s_job = isolate { "):
        yield BASE + "void main() { unsafe { " + start + "field_opens(); }; } }", "unsafe block"
    yield BASE + "void f(const NativeBuffer w_b) { unsafe { w_b[0] = 1; } } void main() {}", "read-only"
    yield BASE + SETUP + "unsafe { s_box = new Box(3); } }", "strong owner"
    yield BASE + SETUP + "unsafe { final int64 v_n = 1; v_n = 2; } }", "final"


def project(root, c):
    invoke(root, c, "create", "cli", "fields")
    app = root / "fields"
    src = app / "src/fields/main.meo"
    exe = app / "build" / ("fields" + c.suffix)
    shutil.copyfile(HERE / "provider.c", app / "provider.c")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.c"\n')
    src.write_text("module fields;\nvoid main() { unsafe { NativeBuffer s_b = new NativeBuffer(1); s_b[1] = 1; } }",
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
        site = "new NativeView(w_item, 0, 1)"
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
