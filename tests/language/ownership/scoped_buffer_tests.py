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
exception Stop { int64 v_code; }
int64 sum(const NativeBuffer w_a, const NativeBuffer w_b) {
    return w_a[0] + w_b[0];
}
int64 size<T : value>(const NativeBuffer w_input, T v_key) { return w_input.count(); }
class Reader { int64 v_index; }
int64 at(Reader w_reader, const NativeBuffer w_input) { return w_input[w_reader?.v_index ?? 0]; }
class Writer {
    void fill(NativeBuffer w_out) {
        NativeView s_range = new NativeView(w_out, 1, 1);
        s_range[0] = 66;
        w_out[0] = 21;
        throw Stop(7);
    }
}
string text(const NativeBuffer w_in) {
    codec.Utf8Decoder s_d = new codec.Utf8Decoder();
    string v_result = s_d.decode(w_in, 1, 1);
    s_d.finish();
    return v_result;
}
void forward(NativeBuffer w_data) {
    Writer s_writer = new Writer();
    s_writer.fill(w_data);
}
void main() {
    NativeBuffer s_bytes = new NativeBuffer(0);
    NativeBuffer w_bytes = s_bytes;
    print(size(w_bytes, 1));
    s_bytes.resize(2);
    try { forward(w_bytes); } catch (Stop v_stop) { print(v_stop.v_code); }
    Reader s_reader = new Reader();
    Reader w_reader = s_reader;
    print(at(w_reader, w_bytes));
    print(sum(w_bytes, w_bytes));
    print(text(w_bytes));
    s_bytes.resize(3);
    print(s_bytes.count());
}
"""

def check_package(root, compiler):
    lib = package(root, "bytebridge", """
        extern "C" int64 inspectBytes(const nativebuffer v_data, int64 v_length);
        extern "C" void setByte(nativebuffer v_data, int64 v_length);
        public string text(const NativeBuffer w_input) {
            return w_input.readUtf8(0, w_input.count());
        }
        public int64 inspect(const NativeBuffer w_input) {
            unsafe { return inspectBytes(w_input, w_input.count()); }
        }
        public void fill(NativeBuffer w_output) {
            unsafe { setByte(w_output, w_output.count()); }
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
            NativeBuffer s_data = new NativeBuffer(0);
            NativeBuffer w_data = s_data;
            b.fill(w_data);
            print(b.inspect(w_data));
            s_data.resize(3);
            b.fill(w_data);
            print(b.inspect(w_data));
            string v_owned = b.text(w_data);
            s_data.resize(0);
            print(v_owned.byteLength());
        }
    """, ["bytebridge"], "application")
    run(app, compiler, "update")
    run(app, run(app, compiler, "build", "--locked"), expected="0\n42\n3")
    api = lib / "src/bytebridge/main.meo"
    original = api.read_text()
    for body, error in [
        (original.replace("fill(NativeBuffer", "fill(const NativeBuffer"), "read-only NativeBuffer"),
        (original + """
            extern "C" void mixed(nativebuffer v_out, const nativebuffer v_in);
            public void bad(NativeBuffer w_data) { unsafe { mixed(w_data, w_data); } }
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
    readonly = "void f(const NativeBuffer w_b) { "
    mutable = "void f(NativeBuffer w_b) { "
    caller = "void main() { NativeBuffer s_b = new NativeBuffer(2); NativeBuffer w_b = s_b; "
    cases = [
        (readonly + "w_b[0] = 1; }", "read-only NativeBuffer"),
        ('import std.text as t; ' + readonly + 'int64 v_n = t.encodeUtf8("x", w_b, 0); }',
         "cannot write through a read-only NativeBuffer"),
        (readonly + 'w_b.writeUtf8("x", 0, 0); }', "read-only NativeBuffer"),
        (readonly + "NativeView s_v = new NativeView(w_b, 0, 1); s_v[0] = 1; }", "read-only NativeView"),
        (readonly + "NativePtr v_p; unsafe { v_p.copyToBuffer(w_b, 0, 0, 1, 1); } }", "read-only NativeBuffer"),
        ("void edit(NativeBuffer w_x) {} " + readonly + "edit(w_b); }", "read-only NativeBuffer"),
        ('import std.filesystem as fs; ' + readonly + 'fs.readAt("x", w_b, 0); }', "read-only NativeBuffer"),
        (mutable + "w_b.resize(1); }", "scoped NativeBuffer"),
        (mutable + "w_b = new NativeBuffer(2); }", "cannot reassign"),
        (mutable + "yield(); }", "buffer borrow"),
        ("void pause() { yield(); } " + readonly + "pause(); }", "buffer borrow"),
        ("alias Size = int64 Function(); " + readonly +
         "Size s_fn = () { return w_b.count(); }; }", "cannot capture a scoped"),
        ("void pair(NativeBuffer w_x, const NativeBuffer w_y) {} " +
         caller + "pair(w_b, w_b); }", "conflicting buffer arguments"),
        ("void pair(const NativeBuffer w_x, NativeBuffer w_y) {} " +
         caller + "pair(w_b, w_b); }", "conflicting buffer arguments"),
        ("void f<T : value>(const NativeBuffer w_in, T v_item) { yield(); } " +
         caller + "f(w_b, 1); }", "buffer borrow"),
        (mutable + "w_b.runAsync(work, 0); }", "scoped NativeBuffer"),
        ("class Bad { NativeBuffer s_field; }", "strong local"),
        ("NativeBuffer escape(NativeBuffer w_b) { return w_b; }", "strong local"),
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
