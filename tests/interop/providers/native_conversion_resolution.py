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
    int64 readUtf8(int64 nValue) { return nValue; }
    int64 writeUtf8(int64 nValue) { return nValue + 1; }
    int64 copyUtf8Z(int64 nValue) { return nValue + 2; }
}
int64 invoke<T : value>(T valueData) {
    own Local obj = new Local();
    return obj.copyUtf8Z(obj.writeUtf8(obj.readUtf8(4)));
}
string dormant<T : value>(T tagValue) {
    own NativeBuffer dataOwner = new NativeBuffer(1);
    dataOwner.writeUtf8("x", 0, 0);
    NativeConstPtr pointerValue = null;
    unsafe { if (false) { return pointerValue.copyUtf8Z(1); } }
    return dataOwner.readUtf8(0, 1);
}
void main() {
    own Local obj = new Local();
    if (obj.readUtf8(1) != 1 || obj.writeUtf8(1) != 2 ||
        obj.copyUtf8Z(1) != 3 || invoke(1) != 7) { throw Wrong(); }
}
"""

BUFFER = """
exception Wrong {}
string roundTrip<T : value>(T itemValue) {
    own NativeBuffer dataOwner = new NativeBuffer(3);
    int64 countValue = dataOwner.writeUtf8("é猫", 0, 0);
    if (countValue != 3 || dataOwner[2] != 231) { throw Wrong(); }
    string savedValue = dataOwner.readUtf8(0, 2);
    dataOwner.resize(0);
    return savedValue;
}
void main() { if (roundTrip(1) != "é") { throw Wrong(); } }
"""

POINTER = """string duplicateItem<T : value>(T itemValue) {
    NativeConstPtr ptr = null;
    unsafe {
        return ptr.copyUtf8Z(1);
    }
}
void main() { duplicateItem(1); }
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
