"""Compare fixed-width Meo operations with Python integers in real projects."""
import argparse
from pathlib import Path
import subprocess
import tempfile
import sys

if not __package__:
    sys.path.append(str(Path(__file__).resolve().parents[3]))

from tests.support.allocations import allocation_probe, audit_allocations, audit_compiler_cleanup


def verify(compiler, root):
    def run(*args, error=None):
        p = subprocess.run([compiler, *args], cwd=app, text=True,
                           capture_output=True, timeout=120)
        assert (p.returncode == 0 if error is None else p.returncode and error in p.stderr), p
        return p.stdout.splitlines()

    app = root
    run("create", "cli", "bitcheck")
    app /= "bitcheck"
    source = app / "src/bitcheck/main.meo"
    declarations = ["module bitcheck;", "import std.console { print };",
                    "flags Access : uint8 { Read = 0o1, Write = 0O10 }",
                    "final Access other = ~Access.Read;",
                    "final uint8 limit = 8;",
                    "final uint16 shifted = 1 << (limit - 1);",
                    "T toggle<T : integer>(T x, T y) { return (x << 1) ^ y; }",
                    "final uint32 rgb = (0xFF8000 >> 8) & 0xFF;",
                    "int64 dynamicShift(int64 count) { return 1 << count; }"]
    lines = ["print(shifted);", "print(1 << (1 + limit));", "print(~1);", "print(1 | 2);", "print(0o7_55 >> 1);",
             "print(other == Access.Write);", "print(toggle<uint16>(3, 1));",
             "print(toggle<int8>(64, 1));", "print(1 << limit);",
             "print((1 << 2) < 5);", "print(1 << 2 < 5);",
             "print(rgb);", "print(0755);", "print(0O7_55);", "print(1<<2+1);",
             "print(16 >> 1 >> 2);", "print(false && (dynamicShift(64) == 0));"]
    expected = ["128", "512", "-2", "3", "246", "true", "7", "-127", "256", "true", "true", "128", "755", "493", "8", "2", "false"]
    for width in (8, 16, 32, 64):
        for signed in (True, False):
            typ = ("int" if signed else "uint") + str(width)
            mask = (1 << width) - 1
            x = -3 if signed else mask - 2
            name = "x" + typ
            lines.append(f"{typ} {name} = {x};")
            for n in (0, 1, width - 1):
                count = f"count{typ}n{n}"
                lines.append(f"uint64 {count} = {n};")
                for op, value in (("<<", x << n), (">>", x >> n)):
                    ident = "v" + str(len(expected))
                    declarations.append(f"final {typ} {ident} = {x} {op} {n};")
                    lines.extend([f"print({ident});", f"print({name} {op} {count});"])
                    value &= mask
                    if signed and value > mask // 2:
                        value -= mask + 1
                    expected.extend([str(value)] * 2)
            lines.extend([f"print(~{name});", f"print(({name} ^ 1) | 2);"])
            expected.extend([str(~x if signed else mask ^ x), str((x ^ 1) | 2)])
    program = "\n".join(declarations + ["void main() {"] + lines + ["}"])
    exe = app / "build" / ("bitcheck" + compiler.suffix)
    for profile in ((), ("--debug",)):
        source.write_text(program, encoding="utf8")
        run("build", *profile)
        actual = subprocess.run([exe], cwd=app, text=True, capture_output=True, check=True)
        assert actual.stdout.splitlines() == expected, actual
        before = exe.read_bytes()
        for bad in ("print(1 << -1);", "uint8 b = 1; print(b << limit);",
                    "uint8 b = 1; print(b << (limit + 1));", "print(false && ((1 << 64) == 0));",
                    "if (false) { uint8 x = 1; print(x >> (4 + 4)); }"):
            source.write_text(program.replace("print(rgb);", bad), encoding="utf8")
            run("build", *profile, error="invalid shift count")
            assert before == exe.read_bytes()
    for bad in ("print(true << 1);", "print(1 << 2.0);", "print(1 >> false);",
                "print(Access.Read << 1);", "print(Access.Read | 1);",
                "uint8 a = 1; uint16 b = 1; print(a ^ b);",
                "print(1 < < 1);", "print(1 >/*gap*/> 1);", "print(1 >>> 1);",
                "int64 x = 1; x <<= 2;", "int64 x = 1; x >>= 2;",
                "print(0o8);", "print(0o_1);", "print(0o2000000000000000000000);"):
        source.write_text(program.replace("print(rgb);", bad), encoding="utf8")
        run("check", error="main.meo:")
    for count in ("64", "-1"):
        source.write_text(program.replace("print(rgb);", f"print(dynamicShift({count}));"),
                          encoding="utf8")
        run("run", error="arithmetic error")
    source.write_text(program, encoding="utf8")
    assert run("run") == expected
    print("PASS integer masks, shifts, octal, rollback and dynamic fault")


def count_matrix(compiler, root):
    # A typed right operand must never change the result of a literal shift.
    app = root / "bitcheck"
    source = app / "src/bitcheck/main.meo"
    types = [prefix + str(width) for width in (8, 16, 32, 64)
             for prefix in ("int", "uint")]
    lines = ["module bitcheck;", "import std.console { print };", "void main() {"]
    expected = []
    for count in types:
        lines.append(f"    {count} by{count} = 1;")
        for left in types:
            width = int(left.split("int")[1])
            top = 1 << (width - 1)
            name = f"result{left}by{count}"
            lines.append(f"    {left} {name} = {top // 2} << by{count};")
            lines.append(f"    print({name} >> by{count});")
            expected.append(str(top // 2 if left.startswith("u") else -(top // 2)))
    lines.append("}")
    source.write_text("\n".join(lines), encoding="utf8")
    result = subprocess.run([compiler, "run"], cwd=app, capture_output=True,
                            text=True, timeout=120)
    assert result.returncode == 0 and result.stdout.splitlines() == expected, result
    print("PASS all 64 left and count type combinations")


def memory(compiler, root):
    # Keep an owner, an embedded element and a weak observer live at the fault.
    program = """import std.console { print };
class Entry { int64 amount = 3; }
void shift(int64 count) {
    own List<embed Entry> entries = new List<embed Entry>();
    entries.add(new Entry());
    weak Entry view = &entries[0];
    print((view?.amount ?? 0) << count);
}
void main() { shift(1); }
"""
    valid = root / "good.meo"
    valid.write_text(program, encoding="utf8")
    audit_allocations(root, compiler, valid, "6")
    rejected = root / "bad.meo"
    rejected.write_text(program.replace("<< count", "<< 64"), encoding="utf8")
    audit_compiler_cleanup(root, compiler, valid, rejected)
    fault = root / "fault.meo"
    fault.write_text(program.replace("shift(1)", "shift(64)"), encoding="utf8")
    probe = allocation_probe(root, compiler, fault)
    result = subprocess.run([probe, "count"], cwd=root, capture_output=True, timeout=45)
    assert result.returncode == 1 and b"arithmetic error" in result.stderr, result
    assert b"final 0" in result.stderr, result
    print("PASS shift fault with zero tracked bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--memory", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="bits ") as folder:
        verify(args.compiler.resolve(strict=True), Path(folder))
        if args.memory:
            count_matrix(args.compiler.resolve(strict=True), Path(folder))
            memory(args.compiler.resolve(strict=True), Path(folder))
