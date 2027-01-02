"""Scoped Meo buffer forwarding, cleanup and negative capability checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import tempfile

from tests.stdlib.packages.package_independence_tests import package, run
from tests.support.test_support import allocation_sites, build_windows_executable, run_command

HERE = TESTS
PROGRAM = """\
module app;
import std.console { print };
import std.native as codec;
exception Stop { int64 codeValue; }
int64 sum(const weak NativeBuffer aView, const weak NativeBuffer bView) {
    return aView[0] + bView[0];
}
int64 size<T : value>(const weak NativeBuffer inputView, T keyValue) { return inputView.count(); }
class Reader { int64 indexValue; }
int64 at(weak Reader reader, const weak NativeBuffer inputView) { return inputView[reader?.indexValue ?? 0]; }
class Writer {
    void fill(weak NativeBuffer outView) {
        own NativeView range = new NativeView(outView, 1, 1);
        range[0] = 66;
        outView[0] = 21;
        throw Stop(7);
    }
}
string text(const weak NativeBuffer inView) {
    own codec.Utf8Decoder dOwner = new codec.Utf8Decoder();
    string resultValue = dOwner.decode(inView, 1, 1);
    dOwner.finish();
    return resultValue;
}
void forward(weak NativeBuffer dataView) {
    own Writer writer = new Writer();
    writer.fill(dataView);
}
void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(0);
    weak NativeBuffer bytesView = bytesOwner;
    print(size(bytesView, 1));
    bytesOwner.resize(2);
    try { forward(bytesView); } catch (Stop stopValue) { print(stopValue.codeValue); }
    own Reader readerOwner = new Reader();
    weak Reader reader = &readerOwner;
    print(at(reader, bytesView));
    print(sum(bytesView, bytesView));
    print(text(bytesView));
    bytesOwner.resize(3);
    print(bytesOwner.count());
}
"""

def check_package(root, compiler):
    lib = package(root, "bytebridge", """
        extern "C" int64 inspectBytes(const nativebuffer dataValue, int64 lengthValue);
        extern "C" void setByte(nativebuffer dataValue, int64 lengthValue);
        public string text(const weak NativeBuffer inputView) {
            return inputView.readUtf8(0, inputView.count());
        }
        public int64 inspect(const weak NativeBuffer inputView) {
            unsafe { return inspectBytes(inputView, inputView.count()); }
        }
        public void fill(weak NativeBuffer outputView) {
            unsafe { setByte(outputView, outputView.count()); }
        }
    """)
    (lib / "native").mkdir()
    (lib / "native/bytes.h").write_text("""
        #include <stdint.h>
        static int64_t inspectBytes(const void *data, int64_t length) {
            return length ? ((const uint8_t *)data)[length - 1] : 0;
        }
        static void setByte(void *data, int64_t length) {
            if (length) ((uint8_t *)data)[length - 1] = 42;
        }
    """)
    with (lib / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource = "native/bytes.h"\n')
    app = package(root, "client", """
        import bytebridge as b;
        import std.console { print };
        void main() {
            own NativeBuffer dataOwner = new NativeBuffer(0);
            weak NativeBuffer dataView = dataOwner;
            b.fill(dataView);
            print(b.inspect(dataView));
            dataOwner.resize(3);
            b.fill(dataView);
            print(b.inspect(dataView));
            string owned = b.text(dataView);
            dataOwner.resize(0);
            print(owned.byteLength());
        }
    """, ["bytebridge"], "application")
    run(app, compiler, "update")
    run(app, run(app, compiler, "build", "--locked"), expected="0\n42\n3")
    api = lib / "src/bytebridge/main.meo"
    original = api.read_text()
    for body, error in [
        (original.replace("fill(NativeBuffer", "fill(const NativeBuffer"), "read-only NativeBuffer"),
        (original + """
            extern "C" void mixed(nativebuffer outValue, const nativebuffer inValue);
            public void bad(weak NativeBuffer dataView) { unsafe { mixed(dataView, dataView); } }
        """, "conflicting buffer arguments"),
    ]:
        api.write_text(body)
        run(app, compiler, "build", "--locked", error=error)
    print("PASS ordinary package forwarding to const and mutable C pointers")


def check(root, compiler, cc):
    app = root / "app"
    app.mkdir()
    source, output = app / "main.meo", root / "program.c"
    emit = (compiler, "--emit-c", source, output)
    source.write_text(PROGRAM)
    run(root, *emit)
    probe = root / "probe.exe"
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS"]
    if os.name == "nt":
        build_windows_executable(compiler, probe, [HERE / "memory/allocations/providers/allocation_probe.c"], root, [root], flags)
    else:
        run(root, cc, *flags, "-I", root, HERE / "memory/allocations/providers/allocation_probe.c", "-o", probe)
    run(root, probe, expected="0\n7\n21\n42\nB\n3")
    sites = allocation_sites(probe, root)
    for site in sites:
        for mode in ("once", "repeat"):
            status, text = run_command([probe, site, mode], root)
            if status != 1 or not re.search(r"MEO ([a-z ]+ allocation|exception storage|weak handle acquisition) failed", text):
                raise AssertionError((site, mode, status, text))
    print(f"PASS scoped calls, views, exception cleanup and {len(sites)} allocation sites twice")

    before = output.read_bytes()
    readonly = "void f(const weak NativeBuffer bView) { "
    mutable = "void f(weak NativeBuffer bView) { "
    caller = "void main() { own NativeBuffer bOwner = new NativeBuffer(2); weak NativeBuffer bView = bOwner; "
    cases = [
        (readonly + "bView[0] = 1; }", "read-only NativeBuffer"),
        ('import std.text as t; ' + readonly + 'int64 nValue = t.encodeUtf8("x", bView, 0); }',
         "cannot write through a read-only NativeBuffer"),
        (readonly + 'bView.writeUtf8("x", 0, 0); }', "read-only NativeBuffer"),
        (readonly + "own NativeView v = new NativeView(bView, 0, 1); v[0] = 1; }", "read-only NativeView"),
        (readonly + "NativePtr p; unsafe { p.copyToBuffer(bView, 0, 0, 1, 1); } }", "read-only NativeBuffer"),
        ("void edit(weak NativeBuffer xView) {} " + readonly + "edit(bView); }", "read-only NativeBuffer"),
        ('import std.filesystem as fs; ' + readonly + 'fs.readAt("x", bView, 0); }', "read-only NativeBuffer"),
        (mutable + "bView.resize(1); }", "scoped NativeBuffer"),
        (mutable + "bView = new NativeBuffer(2); }", "cannot reassign"),
        (mutable + "yield(); }", "buffer borrow"),
        ("void pause() { yield(); } " + readonly + "pause(); }", "buffer borrow"),
        ("alias Size = int64 Function(); " + readonly +
         "own Size fnOwner = () { return bView.count(); }; }", "cannot capture a scoped"),
        ("void pair(weak NativeBuffer xView, const weak NativeBuffer yView) {} " +
         caller + "pair(bView, bView); }", "conflicting buffer arguments"),
        ("void pair(const weak NativeBuffer xView, weak NativeBuffer yView) {} " +
         caller + "pair(bView, bView); }", "conflicting buffer arguments"),
        ("void f<T : value>(const weak NativeBuffer inView, T itemValue) { yield(); } " +
         caller + "f(bView, 1); }", "buffer borrow"),
        (mutable + "bView.runAsync(work, 0); }", "scoped NativeBuffer"),
        ("class Bad { own NativeBuffer field; }", "strong local"),
        ("NativeBuffer escape(weak NativeBuffer bView) { return bView; }", "strong local"),
    ]
    for body, error in cases:
        source.write_text("module app; " + body + ("" if "void main()" in body else " void main() {}"))
        run(root, *emit, error=error)
        if output.read_bytes() != before:
            raise AssertionError("rejection changed previous C output")
    print(f"PASS {len(cases)} scoped buffer rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo scoped buffers ") as tmp:
        check(Path(tmp), args.compiler.resolve(), args.cc.resolve())
        check_package(Path(tmp), args.compiler.resolve())
