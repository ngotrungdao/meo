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
void commit(weak List<string> outView, bool failValue) {
    own List<string> next = new List<string>();
    next.add("new");
    if (failValue) { throw Stop(); }
    weak List<string> nextView = &next;
    outView?.swapContents(nextView);
}
void forward(weak List<string> outView, bool failValue) { commit(outView, failValue); }
int64 sum(const weak NativeBuffer aView, const weak NativeBuffer bView) { return aView[0] + bView[0]; }
void write(weak NativeBuffer dataView) {
    own NativeView viewOwner = new NativeView(dataView, 0, 1);
    viewOwner[0] = 21;
    throw Stop();
}
void exercise() {
    own List<string> long = new List<string>();
    weak List<string> longView = &long;
    own List<string> shortOwner = new List<string>();
    weak List<string> shortView = &shortOwner;
    long.reserve(32);
    shortOwner.add("old");
    int64 iValue = 0;
    while (iValue < 9) {
        long.add("item" + iValue.toString());
        iValue = iValue + 1;
    }
    int64 capacityValue = long.capacity();
    shortOwner.swapContents(longView);
    if (shortOwner.count() != 9 || shortOwner[8] != "item8" || long[0] != "old" ||
        long.capacity() != capacityValue) { throw Stop(); }
    longView?.swapContents(shortView);
    long.swapContents(longView);
    if (long.count() != 9 || shortOwner[0] != "old") { throw Stop(); }
    own List<string> namesOwner = new List<string>();
    weak List<string> aliasView = &namesOwner;
    namesOwner.add("old");
    try { forward(aliasView, true); }
    catch (Stop firstValue) { print(aliasView?.[0] ?? "missing"); }
    forward(aliasView, false);
    print(aliasView?.[0] ?? "missing");
    own NativeBuffer bufOwner = new NativeBuffer(1);
    weak NativeBuffer buf = bufOwner;
    weak NativeBuffer secondView = buf;
    try { write(buf); }
    catch (Stop secondValue) { print(sum(buf, secondView)); }
    bufOwner.resize(2);
    print(bufOwner.count());
}
"""
VALID = CORE + "void main() { exercise(); }"
EXPECTED = "old\nnew\n42\n2"
FILES = "import std.filesystem as fs;\n" + CORE + """
void main() {
    exercise();
    own List<string> namesOwner = new List<string>();
    weak List<string> namesView = &namesOwner;
    weak List<string> dead;
    { own List<string> temp = new List<string>(); dead = &temp; }
    try { fs.listDirectory("entries", dead, 2, 9); throw Stop(); }
    catch (fs.FileError missingValue) { if (missingValue.operationValue != "output") { throw Stop(); } }
    namesOwner.add("previous");
    try { fs.listDirectory("entries", namesView, 1, 32); }
    catch (fs.FileError limitValue) { print(namesOwner[0]); }
    try { fs.listDirectory("entries", namesView, 2, 8); }
    catch (fs.FileError bytesValue) { print(namesOwner[0]); }
    fs.listDirectory("entries", namesView, 2, 9);
    print(namesOwner.count() == 2 && namesOwner.contains("alpha") && namesOwner.contains("beta"));
}
"""
SETUP = """
void main() {
    own List<string> namesOwner = new List<string>();
    weak List<string> namesView = &namesOwner;
    own NativeBuffer bufOwner = new NativeBuffer(1);
    weak NativeBuffer buf = bufOwner;
    weak NativeBuffer secondView = buf;
"""
CASES = [
    ("class A {}", "own A aOwner = new A(); own Set<weak A> items = new Set<weak A>(); items.add(aOwner);", "strong argument"),
    ("void read(const weak NativeBuffer dataView) { weak NativeBuffer aliasView = dataView; aliasView[0] = 0; }", "", "read-only NativeBuffer"),
    ("void f<T : object>(weak T objView) {} class A {}", "own A itemOwner = new A(); f(itemOwner);", "strong argument"),
    ("alias Fn = int64 Function(); void accept(Fn fnValue) {}", "own Fn fnOwner = () { return 1; }; accept(fnOwner);", "strong argument"),
    ("void addName(weak List<string> namesView) { namesView?.add(\"Ada\"); }", "addName(namesOwner);", "strong argument"),
    ("void read(const weak NativeBuffer dataView) {}", "read(bufOwner);", "strong argument"),
    ("class A {} class B { constructor(weak A aView) {} }", "own A aOwner = new A(); own B bOwner = new B(aOwner);", "strong argument"),
    ("class A { void take(weak A aView) {} }", "own A aOwner = new A(); aOwner.take(aOwner);", "strong argument"),
    ("class A {} alias Fn = void Function(weak A); void take(weak A aView) {}", "own A aOwner = new A(); Fn fnValue = take; fnValue(aOwner);", "strong argument"),
    ("class A { static own A rootOwner = new A(); } void take(weak A aView) {}", "take(A.rootOwner);", "strong argument"),
    ("class A {}", "own A aOwner = new A(); own A bOwner = new A.copy(aOwner);", "explicit weak local"),
    ("class A {}", "own A aOwner = new A(); own List<weak A> listOwner = new List<weak A>(); listOwner.add(aOwner);", "strong argument"),
    ("class A {}", "own A aOwner = new A(); own Map<int64,weak A> map = new Map<int64,weak A>(); map.insert(1, aOwner);", "strong argument"),
    ("", "weak NativeBuffer bad;", "requires a local buffer"),
    ("", "buf.resize(2);", "scoped NativeBuffer"),
    ("", "own Task<void> t = async { buf[0] = 1; };", "capture a scoped"),
    ("void pair(weak List<string> aView, weak List<string> bView) {}", "pair(namesOwner, namesOwner);", "strong argument"),
    ("void pair({weak List<string> aView, weak List<string> bView}) {}", "pair(bView = namesView, aView = namesOwner);", "strong argument"),
    ("void write(own List<string> aOwner) {}", "", "ordinary parameters require values or weak references"),
    ("void write(own NativeBuffer aOwner) {}", "", "ordinary parameters require values or weak references"),
    ("", "namesView?.swapContents(namesOwner);", "strong argument"),
    ("", "namesOwner.swapContents(namesOwner);", "strong argument"),
    ("void pair(const weak NativeBuffer aView, weak NativeBuffer bView) {}", "pair(buf, secondView);", "conflicting buffer"),
    ("void pair(weak NativeBuffer aView, const weak NativeBuffer bView) {}", "pair(buf, secondView);", "conflicting buffer"),
    ("void pair({weak NativeBuffer aView, weak NativeBuffer bView}) {}", "pair(bView = buf, aView = secondView);", "conflicting buffer"),
    ("void write(weak NativeBuffer bView) {} void f(const weak NativeBuffer inView) { write(inView); }", "", "read-only NativeBuffer"),
    ("void f(const weak NativeBuffer inView) { own NativeView v = new NativeView(inView, 0, 1); v[0] = 2; }", "", "read-only NativeView"),
    ("void f(weak NativeBuffer inView) { inView.resize(2); }", "", "scoped NativeBuffer"),
    ("void f(const weak NativeView inView) {}", "f(buf);", "c_reply dispatch"),
    ("void f(weak NativeBuffer inView) { own Task<void> t = async { inView[0] = 1; }; }", "", "capture a scoped"),
    ("alias Size = int64 Function(); void f(weak NativeBuffer inView) { own Size fnOwner = () { return inView.count(); }; }", "", "capture a scoped"),
    ("enum Mode { Ready void pause() { yield(); } } void f(weak NativeBuffer inView) { Mode mValue = Mode.Ready; mValue.pause(); }", "", "borrow"),
    ("void pause() { yield(); } void f(const weak NativeBuffer inView) { pause(); }", "", "borrow"),
    ("class Obj {} void f(own Obj argOwner) {}", "", "ordinary parameters require values or weak references"),
    ('extern "C" void write(nativebuffer p); void f(const weak NativeBuffer inView) { unsafe { write(inView); } }', "", "read-only NativeBuffer"),
    ('extern "C" void pair(nativebuffer p, const nativebuffer qValue); void f(weak NativeBuffer inView) { unsafe { pair(inView, inView); } }', "", "conflicting buffer"),
    ('extern "C" void pair(nativebuffer p, nativebuffer qValue);', "unsafe { pair(buf, bufOwner); }", "conflicting buffer"),
    ('extern "C" void pair(nativebuffer p, nativebuffer qValue);', "unsafe { pair(bufOwner, buf); }", "conflicting buffer"),
    ('export "C" void resize(own NativeBuffer outOwner) { outOwner.resize(2); } void f(weak NativeBuffer inView) { resize(inView); }', "", "cannot forward a scoped buffer"),
    ("void f(weak NativeBuffer inView) { inView = new NativeBuffer(1); }", "", "cannot reassign"),
    ("void f(weak NativeBuffer inView) { own Isolate<void> i = isolate { inView[0] = 1; }; }", "", "capture"),
    ("void f(const weak NativeView inView) { inView[0] = 1; }", "", "read-only NativeView"),
]


def invalid():
    for declaration, call, message in CASES:
        yield declaration + SETUP + "    " + call + "\n}\n", message


def project(root, c):
    invoke(root, c, "create", "cli", "borrowtest")
    app = root / "borrowtest"
    entries = app / "entries"
    entries.mkdir()
    for name in ("alpha", "beta"):
        (entries / name).write_bytes(b"")
    src = app / "src/borrowtest/main.meo"
    exe = app / "build" / ("borrowtest" + c.suffix)
    src.write_text("module borrowtest;\n" + FILES, encoding="utf-8")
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
        src.write_text("module borrowtest;\n" + program, encoding="utf-8")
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
