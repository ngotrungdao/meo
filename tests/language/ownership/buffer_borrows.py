"""Phases 30.4 and 30.11. Borrow validation, exception cleanup and staged directory output."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

CORE = """import std.console { print };
exception Stop {}
void commit(List<string> w_out, bool v_fail) {
    List<string> s_next = new List<string>();
    s_next.add("new");
    if (v_fail) { throw Stop(); }
    List<string> w_next = s_next;
    w_out?.swapContents(w_next);
}
void forward(List<string> w_out, bool v_fail) { commit(w_out, v_fail); }
int64 sum(const NativeBuffer w_a, const NativeBuffer w_b) { return w_a[0] + w_b[0]; }
void write(NativeBuffer w_data) {
    NativeView s_view = new NativeView(w_data, 0, 1);
    s_view[0] = 21;
    throw Stop();
}
void exercise() {
    List<string> s_long = new List<string>();
    List<string> w_long = s_long;
    List<string> s_short = new List<string>();
    List<string> w_short = s_short;
    s_long.reserve(32);
    s_short.add("old");
    int64 v_i = 0;
    while (v_i < 9) {
        s_long.add("item" + v_i.toString());
        v_i = v_i + 1;
    }
    int64 v_capacity = s_long.capacity();
    s_short.swapContents(w_long);
    if (s_short.count() != 9 || s_short[8] != "item8" || s_long[0] != "old" ||
        s_long.capacity() != v_capacity) { throw Stop(); }
    w_long?.swapContents(w_short);
    s_long.swapContents(w_long);
    if (s_long.count() != 9 || s_short[0] != "old") { throw Stop(); }
    List<string> s_names = new List<string>();
    List<string> w_alias = s_names;
    s_names.add("old");
    try { forward(w_alias, true); }
    catch (Stop v_first) { print(w_alias?.[0] ?? "missing"); }
    forward(w_alias, false);
    print(w_alias?.[0] ?? "missing");
    NativeBuffer s_buf = new NativeBuffer(1);
    NativeBuffer w_buf = s_buf;
    NativeBuffer w_second = w_buf;
    try { write(w_buf); }
    catch (Stop v_second) { print(sum(w_buf, w_second)); }
    s_buf.resize(2);
    print(s_buf.count());
}
"""
VALID = CORE + "void main() { exercise(); }"
EXPECTED = "old\nnew\n42\n2"
FILES = "import std.filesystem as fs;\n" + CORE + """
void main() {
    exercise();
    List<string> s_names = new List<string>();
    List<string> w_names = s_names;
    List<string> w_dead;
    { List<string> s_temp = new List<string>(); w_dead = s_temp; }
    try { fs.listDirectory("entries", w_dead, 2, 9); throw Stop(); }
    catch (fs.FileError v_missing) { if (v_missing.v_operation != "output") { throw Stop(); } }
    s_names.add("previous");
    try { fs.listDirectory("entries", w_names, 1, 32); }
    catch (fs.FileError v_limit) { print(s_names[0]); }
    try { fs.listDirectory("entries", w_names, 2, 8); }
    catch (fs.FileError v_bytes) { print(s_names[0]); }
    fs.listDirectory("entries", w_names, 2, 9);
    print(s_names.count() == 2 && s_names.contains("alpha") && s_names.contains("beta"));
}
"""
SETUP = """
void main() {
    List<string> s_names = new List<string>();
    List<string> w_names = s_names;
    NativeBuffer s_buf = new NativeBuffer(1);
    NativeBuffer w_buf = s_buf;
    NativeBuffer w_second = w_buf;
"""
CASES = [
    ("class A {}", "A s_a = new A(); Set<weak A> s_items = new Set<weak A>(); s_items.add(s_a);", "strong argument"),
    ("void read(const NativeBuffer w_data) { NativeBuffer w_alias = w_data; w_alias[0] = 0; }", "", "read-only NativeBuffer"),
    ("void f<T : object>(T w_obj) {} class A {}", "A s_item = new A(); f(s_item);", "strong argument"),
    ("alias Fn = int64 Function(); void accept(Fn v_fn) {}", "Fn s_fn = () { return 1; }; accept(s_fn);", "strong argument"),
    ("void addName(List<string> w_names) { w_names?.add(\"Ada\"); }", "addName(s_names);", "strong argument"),
    ("void read(const NativeBuffer w_data) {}", "read(s_buf);", "strong argument"),
    ("class A {} class B { constructor(A w_a) {} }", "A s_a = new A(); B s_b = new B(s_a);", "strong argument"),
    ("class A { void take(A w_a) {} }", "A s_a = new A(); s_a.take(s_a);", "strong argument"),
    ("class A {} alias Fn = void Function(weak A); void take(A w_a) {}", "A s_a = new A(); Fn v_fn = take; v_fn(s_a);", "strong argument"),
    ("class A { static A s_root = new A(); } void take(A w_a) {}", "take(A.s_root);", "strong argument"),
    ("class A {}", "A s_a = new A(); A s_b = new A.copy(s_a);", "explicit w_"),
    ("class A {}", "A s_a = new A(); List<weak A> s_list = new List<weak A>(); s_list.add(s_a);", "strong argument"),
    ("class A {}", "A s_a = new A(); Map<int64,weak A> s_map = new Map<int64,weak A>(); s_map.insert(1, s_a);", "strong argument"),
    ("", "NativeBuffer w_bad;", "requires a local buffer"),
    ("", "w_buf.resize(2);", "scoped NativeBuffer"),
    ("", "Task<void> s_t = async { w_buf[0] = 1; };", "capture a scoped"),
    ("void pair(List<string> w_a, List<string> w_b) {}", "pair(s_names, s_names);", "strong argument"),
    ("void pair({List<string> w_a, List<string> w_b}) {}", "pair(w_b = w_names, w_a = s_names);", "strong argument"),
    ("void write(List<string> s_a) {}", "", "requires w_"),
    ("void write(NativeBuffer s_a) {}", "", "requires a w_"),
    ("", "w_names?.swapContents(s_names);", "strong argument"),
    ("", "s_names.swapContents(s_names);", "strong argument"),
    ("void pair(const NativeBuffer w_a, NativeBuffer w_b) {}", "pair(w_buf, w_second);", "conflicting buffer"),
    ("void pair(NativeBuffer w_a, const NativeBuffer w_b) {}", "pair(w_buf, w_second);", "conflicting buffer"),
    ("void pair({NativeBuffer w_a, NativeBuffer w_b}) {}", "pair(w_b = w_buf, w_a = w_second);", "conflicting buffer"),
    ("void write(NativeBuffer w_b) {} void f(const NativeBuffer w_in) { write(w_in); }", "", "read-only NativeBuffer"),
    ("void f(const NativeBuffer w_in) { NativeView s_v = new NativeView(w_in, 0, 1); s_v[0] = 2; }", "", "read-only NativeView"),
    ("void f(NativeBuffer w_in) { w_in.resize(2); }", "", "scoped NativeBuffer"),
    ("void f(const NativeView w_in) {}", "f(w_buf);", "c_reply dispatch"),
    ("void f(NativeBuffer w_in) { Task<void> s_t = async { w_in[0] = 1; }; }", "", "capture a scoped"),
    ("alias Size = int64 Function(); void f(NativeBuffer w_in) { Size s_fn = () { return w_in.count(); }; }", "", "capture a scoped"),
    ("enum Mode { Ready void pause() { yield(); } } void f(NativeBuffer w_in) { Mode v_m = Mode.Ready; v_m.pause(); }", "", "borrow"),
    ("void pause() { yield(); } void f(const NativeBuffer w_in) { pause(); }", "", "borrow"),
    ("class Obj {} void f(Obj s_arg) {}", "", "requires w_"),
    ('extern "C" void write(nativebuffer v_p); void f(const NativeBuffer w_in) { unsafe { write(w_in); } }', "", "read-only NativeBuffer"),
    ('extern "C" void pair(nativebuffer v_p, const nativebuffer v_q); void f(NativeBuffer w_in) { unsafe { pair(w_in, w_in); } }', "", "conflicting buffer"),
    ('extern "C" void pair(nativebuffer v_p, nativebuffer v_q);', "unsafe { pair(w_buf, s_buf); }", "conflicting buffer"),
    ('extern "C" void pair(nativebuffer v_p, nativebuffer v_q);', "unsafe { pair(s_buf, w_buf); }", "conflicting buffer"),
    ('export "C" void resize(NativeBuffer s_out) { s_out.resize(2); } void f(NativeBuffer w_in) { resize(w_in); }', "", "cannot forward a scoped buffer"),
    ("void f(NativeBuffer w_in) { w_in = new NativeBuffer(1); }", "", "cannot reassign"),
    ("void f(NativeBuffer w_in) { Isolate<void> s_i = isolate { w_in[0] = 1; }; }", "", "capture"),
    ("void f(const NativeView w_in) { w_in[0] = 1; }", "", "read-only NativeView"),
]


def invalid():
    for declaration, call, message in CASES:
        yield declaration + SETUP + "    " + call + "\n}\n", message


def project(root, c):
    invoke(root, c, "create", "cli", "borrow")
    app = root / "borrow"
    entries = app / "entries"
    entries.mkdir()
    for name in ("alpha", "beta"):
        (entries / name).write_bytes(b"")
    src = app / "src/borrow/main.meo"
    exe = app / "build" / ("borrow" + c.suffix)
    src.write_text("module borrow;\n" + FILES, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    expected = EXPECTED + "\nprevious\nprevious\ntrue"
    for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
        p = invoke(app, *args)
        if p.stdout.strip() != expected:
            raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    for i, (program, message) in enumerate(invalid(), 1):
        src.write_text("module borrow;\n" + program, encoding="utf-8")
        published.reject(i, message)
    published.verify(expected)
    print("PASS scoped borrows, directory staging and rollback", i, flush=True)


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
            valid = root / "good.meo"
            valid.write_text(VALID, encoding="utf-8")
            audit_allocations(root, c, valid, EXPECTED)
            bad = []
            for i, (program, _) in enumerate(invalid()):
                suffix = ".native.meo" if 'extern "C"' in program else ".meo"
                path = root / f"reject{i}{suffix}"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, valid, *bad)
