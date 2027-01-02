#!/usr/bin/env python3
"""Exercise flags diagnostics, conversions, and imports."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import tempfile

from tests.support.test_support import run_command


CASES = (
    ("flags F : int32 { A } void main() {}", "unsigned backing type"),
    ("flags F {} void main() {}", "cannot be empty"),
    ("flags F { A = -1 } void main() {}", "cannot be negative"),
    ("flags F { A = 0 } void main() {}", "nonzero powers of two"),
    ("flags F { A = 3 } void main() {}", "nonzero powers of two"),
    ("flags F { A = 1, B = 1 } void main() {}", "duplicate enum value"),
    ("flags F : uint8 { A = 128, B } void main() {}", "overflows its backing type"),
    ("flags F : uint8 { A = 256 } void main() {}", "does not fit its backing type"),
    ("flags F { none } void main() {}", "conflicts with a built-in member"),
    ("flags F { all } void main() {}", "conflicts with a built-in member"),
    ("flags F { A } flags G { A } void main() { F xValue = F.A | G.A; }", "expected F, got G"),
    ("flags F { A } void main() { F xValue = F.A | 1; }", "expected F, got int64"),
    ("import std.console { print }; void main() { print(true | false); }", "requires flags operands"),
    ("import std.console { print }; void main() { print(~true); }", "requires flags operands"),
    ("flags F { A } void main() { F xValue = F.A + F.A; }", "arithmetic requires numeric operands"),
    ("flags F { A } void main() { F xValue = 1; }", "expected F, got int64"),
    ("import std.console { print }; flags F { A } void main() { print(F.A.has()); }", "expects one positional flags argument"),
    ("import std.console { print }; flags F { A } flags G { A } void main() { print(F.A.has(G.A)); }", "expected F, got G"),
    ("import std.console { print }; flags F { A } void main() { F? xValue; print(~xValue); }", "nullable value types were removed"),
    ("import std.console { print }; flags F { A } class Box { F bits = F.A; } "
     "void main() { weak Box view; F result = ~view?.bits; }", "expected non-null F"),
    ("import std.console { print }; flags F { A } void main() { print(F.A.name()); }", "flags values do not support name()"),
    ("import std.console { print }; flags F { A, B } void main() { F xValue = F.A; switch (xValue) { case F.A: print(1); case F.B: print(2); } }",
     "flags switch requires a default arm"),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="flags-tests-") as directory:
        root = Path(directory)
        source = root / "main.meo"
        output = root / "program.c"
        for program, error in CASES:
            source.write_text(program, encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", source, output], root)
            if status == 0 or error not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected flags rejection '{error}': {text}")

        source.write_text(
            "import std.console { print }; flags F : uint64 { High = 9223372036854775808 } void main() { print(F.High.toInt64()); }",
            encoding="utf-8"
        )
        status, text = run_command([compiler, source], root)
        if status:
            raise RuntimeError(f"Wide flags fixture failed to compile: {text}")
        suffix = ".exe" if os.name == "nt" else ""
        status, text = run_command([root / ("main" + suffix)], root)
        if status != 1 or "ConversionError" not in text:
            raise RuntimeError(f"Wide flags conversion was not rejected: {text}")

        app = root / "app"
        library = root / "permissions"
        app.mkdir()
        library.mkdir()
        (library / "main.meo").write_text(
            "module permissions; public flags Access { Read, Write }", encoding="utf-8"
        )
        (app / "main.meo").write_text(
            "module app; import std.console { print }; import permissions { Access }; void main() { Access xValue = Access.Read | Access.Write; print(xValue == Access.all); }",
            encoding="utf-8"
        )
        status, text = run_command([compiler, app / "main.meo"], root)
        if status:
            raise RuntimeError(f"Imported flags failed to compile: {text}")
        status, text = run_command([app / ("main" + suffix)], root)
        if status or text != "true":
            raise RuntimeError(f"Imported flags failed: {text}")
        print(f"PASS flags rejection and wide conversion ({len(CASES)} cases)")


if __name__ == "__main__":
    main()
