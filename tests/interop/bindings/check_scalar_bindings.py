"""Check V1 scalar append declarations in a disposable installation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import shutil
import subprocess
import tempfile
import time
from statistics import median

FIXTURES = TESTS


def emit(tool, src, out, valid=True):
    previous = out.read_bytes() if out.exists() else None
    result = subprocess.run([tool, "--emit-c", src, out], capture_output=True)
    if valid:
        assert result.returncode == 0, result.stderr
    else:
        assert result.returncode > 0 and result.stderr, result
        assert out.read_bytes() == previous, "failed emission changed existing output"


def measure(tool, cc, root, case):
    src = input_path(case + '.meo')
    out, exe = root / "program.c", root / "test.exe"
    samples = []
    for _ in range(4):
        start = time.perf_counter()
        emit(tool, src, out)
        samples.append(time.perf_counter() - start)
    start = time.perf_counter()
    subprocess.run([cc, "-std=c99", "-O2", out, "-lm", "-o", exe], check=True)
    build = time.perf_counter() - start
    size = exe.stat().st_size
    output = subprocess.check_output([exe])
    subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                    "-I", root, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe], check=True)
    measured = subprocess.run([exe, "count"], capture_output=True, check=True)
    assert measured.stdout == output
    count = measured.stderr.decode().strip()
    assert count.startswith("allocation attempts "), count
    print(f"PASS {case} C={out.stat().st_size} exe={size} emit={median(samples[1:])*1000:.1f}ms "
          f"link+compile={build*1000:.1f}ms {count}")
    return output, count


def check(tool, cc, root):
    src, out = root / "main.meo", root / "program.c"
    exe = root / "probe.exe"
    subprocess.run([cc, "-std=c99", "-I", root, FIXTURES / "language/numbers/providers/numeric_conversion_probe.c",
                    "-lm", "-o", exe], check=True)
    subprocess.run([exe], check=True)
    src.write_text("void unused() { true.toString(); } void main() { (7).toString(); }")
    emit(tool, src, out)
    code = out.read_bytes()
    assert b"meo_text_append_int(" in code
    for other in ("int8", "uint", "bool", "float", "char4"):
        assert ("meo_text_append_" + other + "(").encode() not in code
    index = root / "stdlib/default-bindings.toml"
    declaration = root / "stdlib/text/src/text/format_integer.meo"
    for path, changes in [
        (index, [("std.text.format_integer", "std.textcase.format_integer"),
                 ("std.text.format_integer", "std.text.format_float"),
                 ("std.text.format_integer", "std.text.unknown"),
                 ("[append]", '[append]\nint64 = "std.text.duplicate"')]),
        (declaration, [("atomic_safe", ""), ("c_out string", "string"),
                       ("int64 valueData", "c_inout int64 valueData"),
                       ("int64 valueData", "uint64 valueData"),
                       ("extern", "public extern"), ("module text;", "module other;"),
                       ("// meo:binding int8", "// meo:binding int16"),
                       ("// meo:binding int64", "// meo:binding missing")]),
    ]:
        original = path.read_text(encoding="utf-8")
        for before, after in changes:
            assert before in original
            path.write_text(original.replace(before, after), encoding="utf-8")
            emit(tool, src, out, False)
        path.write_text(original, encoding="utf-8")
    emit(tool, src, out)
    assert out.read_bytes() == code
    for bad in ("int64? nValue = null; nValue.toString()", "(7).toString<int64>()",
                "(7).toString(1)", "(7).toString(valueData: 7)"):
        src.write_text("void main() { " + bad + "; }")
        emit(tool, src, out, False)
    for name in ("src/text/format_integer.meo", "native/integer.h", "meo.toml"):
        path = root / "stdlib/text" / name
        path.write_text(path.read_text(encoding="utf-8").replace(
            "meo_text_append_int(", "customDecimal(").replace(
            '"meo_text_append_int"', '"customDecimal"'), encoding="utf-8")
    src.write_text('exception Wrong {} void main() { if ((7).toString() != "7" || '
                   '`${7}` != "7") { throw Wrong(); } }')
    emit(tool, src, out)
    assert b"customDecimal(" in out.read_bytes() and b"meo_text_append_int(" not in out.read_bytes()
    subprocess.run([cc, "-std=c99", out, "-lm", "-o", exe], check=True)
    subprocess.run([exe], check=True)
    print("PASS scalar selection, 12 invalid contracts, preservation, restoration and private rename")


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
        baseline = None
        if args.reference:
            reference = args.reference.resolve()
            folder = root / "baseline"
            folder.mkdir()
            shutil.copytree(reference.parent / "stdlib", folder / "stdlib")
            baseline = Path(shutil.copy2(reference, folder))
        cases = ["phase96_scalar"]
        if baseline:
            cases = ["float_formatting", "list_join"] + cases
        for case in cases:
            expected = measure(baseline, cc, folder, case) if baseline else None
            candidate = measure(tool, cc, root, case)
            assert expected is None or expected == candidate, case
        check(tool, cc, root)


if __name__ == "__main__":
    main()
