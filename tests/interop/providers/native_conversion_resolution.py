"""Regression controls for typed native conversion dependency selection."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import tempfile

from tests.stdlib.packages.package_independence_tests import run


UNRELATED = """
exception Wrong {}
class Local {
    int64 readUtf8(int64 v_n) { return v_n; }
    int64 writeUtf8(int64 v_n) { return v_n + 1; }
    int64 copyUtf8Z(int64 v_n) { return v_n + 2; }
}
int64 invoke<T : value>(T v_value) {
    Local s_obj = new Local();
    return s_obj.copyUtf8Z(s_obj.writeUtf8(s_obj.readUtf8(4)));
}
string dormant<T : value>(T v_tag) {
    NativeBuffer s_data = new NativeBuffer(1);
    s_data.writeUtf8("x", 0, 0);
    NativeConstPtr v_pointer = null;
    unsafe { if (false) { return v_pointer.copyUtf8Z(1); } }
    return s_data.readUtf8(0, 1);
}
void main() {
    Local s_obj = new Local();
    if (s_obj.readUtf8(1) != 1 || s_obj.writeUtf8(1) != 2 ||
        s_obj.copyUtf8Z(1) != 3 || invoke(1) != 7) { throw Wrong(); }
}
"""

BUFFER = """
exception Wrong {}
string roundTrip<T : value>(T v_item) {
    NativeBuffer s_data = new NativeBuffer(3);
    int64 v_count = s_data.writeUtf8("é猫", 0, 0);
    if (v_count != 3 || s_data[2] != 231) { throw Wrong(); }
    string v_saved = s_data.readUtf8(0, 2);
    s_data.resize(0);
    return v_saved;
}
void main() { if (roundTrip(1) != "é") { throw Wrong(); } }
"""

POINTER = """string copy<T : value>(T v_item) {
    NativeConstPtr v_ptr = null;
    unsafe {
        return v_ptr.copyUtf8Z(1);
    }
}
void main() { copy(1); }
"""


def check(root, compiler, cc):
    # An implicit conversion needs only the API snapshot. No installed library
    # may be consulted to resolve a similarly named user method.
    tool = Path(shutil.copy2(compiler, root))
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    for program in (UNRELATED, BUFFER, POINTER):
        src.write_text(program, encoding="utf-8")
        run(root, tool, "--emit-c", src, out)
        code = out.read_text(encoding="utf-8")
        for marker in ("MeoUtf8Result", "MEO_UTF8_MALFORMED", "NativeStringError".encode().hex()):
            assert (marker in code) == (program != UNRELATED), marker
        assert "meoStreamPrefix(" not in code
        run(root, cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", out, "-lm", "-o", exe)
        if program == POINTER:
            run(root, exe, error=f"uncaught exception 'NativeStringError' at {src.resolve().as_posix()}:4")
        else:
            run(root, exe, expected="")
    print("PASS unrelated methods, dormant and specialized generics, partial transfer and pointer site")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        check(Path(folder), args.compiler.resolve(), args.cc.resolve())
