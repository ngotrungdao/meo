"""Check the private list view and replace the std.text declaration in isolation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import subprocess
import tempfile

from tests.interop.bindings.check_scalar_bindings import FIXTURES, emit, measure


def check(tool, cc, root):
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    src.write_text('void dead() { List<string> s_l = new List<string>(); s_l.join("-"); } '
                   'void main() { "true".parseBool(); }')
    emit(tool, src, out)
    code = out.read_bytes()
    for name in (b"meo_text_join(", b"meo_string_list_begin(", b"meo_string_list_at("):
        assert name not in code, name
    src.write_text('exception Wrong {} void main() { List<string> s_l = new List<string>(); '
                   's_l.add("A"); s_l.add("B"); if (s_l.join("-") != "A-B") { throw Wrong(); } }')
    emit(tool, src, out)
    original = out.read_bytes()
    assert b"meo_string_list_begin(" in original and b"meo_text_item(" not in original
    subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                    FIXTURES / "language/collections/providers/string_list_view_probe.c", "-lm", "-o", exe], check=True)
    subprocess.run([exe, "ok"], check=True)
    for mode in ("index", "extent", "overflow", "generation", "write", "nested", "expired", "stale"):
        result = subprocess.run([exe, mode], text=True, capture_output=True, timeout=10)
        expected = ("limit exceeded" if mode == "generation" else
                    "cannot structurally modify" if mode in ("nested", "write") else "index out of bounds")
        assert result.returncode == 1 and expected in result.stderr, (mode, result)
    lib = root / "stdlib"
    unit = lib / "text/src/text/join.meo"
    index = lib / "default-bindings.toml"
    for path, old, new in [
        (index, "std.text.join", "std.text.missing"),
        (index, "std.text.join", "std.textcase.join"),
        (index, "std.text.join", "std.text.template"),
        (unit, "atomic_safe", ""),
        (unit, "uint64", "NativePtr"),
        (unit, "c_in string", "c_inout string"),
        (unit, "extern", "public extern"),
    ]:
        saved = path.read_text(encoding="utf-8")
        assert old in saved
        path.write_text(saved.replace(old, new), encoding="utf-8")
        emit(tool, src, out, False)
        path.write_text(saved, encoding="utf-8")
    emit(tool, src, out)
    assert out.read_bytes() == original
    for path in (unit, lib / "text/meo.toml", lib / "text/native/join.h"):
        path.write_text(path.read_text(encoding="utf-8").replace("meo_text_join", "alternateJoin"),
                        encoding="utf-8")
    emit(tool, src, out)
    assert b"alternateJoin(" in out.read_bytes() and b"meo_text_join(" not in out.read_bytes()
    subprocess.run([cc, "-std=c99", out, "-lm", "-o", exe], check=True)
    subprocess.run([exe], check=True)
    print("PASS join omission, view bounds, mutations, expiry, overflow, restoration and private rename")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        tool = Path(shutil.copy2(args.compiler.resolve(), root))
        shutil.copytree(args.compiler.resolve().parent / "stdlib", root / "stdlib")
        cc = args.cc.resolve()
        if args.reference:
            baseline = root / "baseline"
            baseline.mkdir()
            ref = Path(shutil.copy2(args.reference.resolve(), baseline))
            shutil.copytree(args.reference.resolve().parent / "stdlib", baseline / "stdlib")
            for name in ("phase96_join", "list_join"):
                expected = measure(ref, cc, baseline, name)
                assert expected == measure(tool, cc, root, name)
        check(tool, cc, root)


if __name__ == "__main__":
    main()
