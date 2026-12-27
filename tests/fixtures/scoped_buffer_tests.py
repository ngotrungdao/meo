"""Scoped Meo buffer forwarding, cleanup and negative capability checks."""
import argparse
import os
from pathlib import Path
import re
import tempfile

from package_independence_tests import package, run
from test_support import allocation_sites, build_windows_executable, run_command

HERE = Path(__file__).resolve().parent
PROGRAM = """\
module app;
import std.console { print };
import std.native as codec;
exception Stop { int64 v_code; }
int64 sum(const NativeBuffer s_a, const NativeBuffer s_b) {
    return s_a[0] + s_b[0];
}
int64 size<T : value>(const NativeBuffer s_input, T v_key) { return s_input.count(); }
struct Reader {
    int64 v_index;
    int64 at(const NativeBuffer s_input) { return s_input[this.v_index]; }
}
class Writer {
    void fill(NativeBuffer s_out) {
        NativeView s_range = new NativeView(s_out, 1, 1);
        s_range[0] = 66;
        s_out[0] = 21;
        throw Stop(7);
    }
}
string text(const NativeBuffer s_in) {
    codec.Utf8Decoder s_d = new codec.Utf8Decoder();
    string v_result = s_d.decode(s_in, 1, 1);
    s_d.finish();
    return v_result;
}
void forward(NativeBuffer s_data) {
    Writer s_writer = new Writer();
    s_writer.fill(s_data);
}
void main() {
    NativeBuffer s_bytes = new NativeBuffer(0);
    print(size(s_bytes, 1));
    s_bytes.resize(2);
    try { forward(s_bytes); } catch (Stop v_stop) { print(v_stop.v_code); }
    Reader v_reader;
    print(v_reader.at(s_bytes));
    print(sum(s_bytes, s_bytes));
    print(text(s_bytes));
    s_bytes.resize(3);
    print(s_bytes.count());
}
"""

def check_package(root, compiler):
    lib = package(root, "bytebridge", """
        extern "C" int64 inspectBytes(const nativebuffer v_data, int64 v_length);
        extern "C" void setByte(nativebuffer v_data, int64 v_length);
        public string text(const NativeBuffer s_input) {
            return s_input.readUtf8(0, s_input.count());
        }
        public int64 inspect(const NativeBuffer s_input) {
            unsafe { return inspectBytes(s_input, s_input.count()); }
        }
        public void fill(NativeBuffer s_output) {
            unsafe { setByte(s_output, s_output.count()); }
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
            b.fill(s_data);
            print(b.inspect(s_data));
            s_data.resize(3);
            b.fill(s_data);
            print(b.inspect(s_data));
            string v_owned = b.text(s_data);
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
            public void bad(NativeBuffer s_data) { unsafe { mixed(s_data, s_data); } }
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
        build_windows_executable(compiler, probe, [HERE / "allocation_probe.c"], root, [root], flags)
    else:
        run(root, cc, *flags, "-I", root, HERE / "allocation_probe.c", "-o", probe)
    run(root, probe, expected="0\n7\n21\n42\nB\n3")
    sites = allocation_sites(probe, root)
    for site in sites:
        for mode in ("once", "repeat"):
            status, text = run_command([probe, site, mode], root)
            if status != 1 or not re.search(r"MEO ([a-z ]+ allocation|exception storage|weak handle acquisition) failed", text):
                raise AssertionError((site, mode, status, text))
    print(f"PASS scoped calls, views, exception cleanup and {len(sites)} allocation sites twice")

    before = output.read_bytes()
    readonly = "void f(const NativeBuffer s_b) { "
    mutable = "void f(NativeBuffer s_b) { "
    caller = "void main() { NativeBuffer s_b = new NativeBuffer(2); "
    cases = [
        (readonly + "s_b[0] = 1; }", "read-only NativeBuffer"),
        ('import std.text as t; ' + readonly + 'int64 v_n = t.encodeUtf8("x", s_b, 0); }',
         "cannot write through a read-only NativeBuffer"),
        (readonly + 's_b.writeUtf8("x", 0, 0); }', "read-only NativeBuffer"),
        (readonly + "NativeView s_v = new NativeView(s_b, 0, 1); s_v[0] = 1; }", "read-only NativeView"),
        (readonly + "NativePtr v_p; unsafe { v_p.copyToBuffer(s_b, 0, 0, 1, 1); } }", "read-only NativeBuffer"),
        ("void edit(NativeBuffer s_x) {} " + readonly + "edit(s_b); }", "read-only NativeBuffer"),
        ('import std.filesystem as fs; ' + readonly + 'fs.readAt("x", s_b, 0); }', "read-only NativeBuffer"),
        (mutable + "s_b.resize(1); }", "scoped NativeBuffer"),
        (mutable + "s_b = new NativeBuffer(2); }", "cannot reassign"),
        (mutable + "yield(); }", "buffer borrow"),
        ("void pause() { yield(); } " + readonly + "pause(); }", "buffer borrow"),
        ("alias Size = int64 Function(); " + readonly +
         "Size s_fn = () { return s_b.count(); }; }", "cannot capture a scoped"),
        ("void pair(NativeBuffer s_x, const NativeBuffer s_y) {} " +
         caller + "pair(s_b, s_b); }", "conflicting buffer arguments"),
        ("void pair(const NativeBuffer s_x, NativeBuffer s_y) {} " +
         caller + "pair(s_b, s_b); }", "conflicting buffer arguments"),
        ("void f<T : value>(const NativeBuffer s_in, T v_item) { yield(); } " +
         caller + "f(s_b, 1); }", "buffer borrow"),
        (mutable + "s_b.runAsync(work, 0); }", "scoped NativeBuffer"),
        ("class Bad { NativeBuffer s_field; }", "strong local"),
        ("NativeBuffer escape(NativeBuffer s_b) { return s_b; }", "strong local"),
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
