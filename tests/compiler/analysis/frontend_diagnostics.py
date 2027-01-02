"""Compare V1 first-error rendering and publication using identical paths."""
import argparse
from pathlib import Path
import subprocess

CASES = (
    "void main() {\r\n int64 aValue = ;\n int64 bValue = ;\n}",
    "void main() { { return (1; return (2; } }",
    "void main() { int64 aValue = ",
    "void main() { int64 aValue = ; /*",
    "void f() {} void f() {} void main() {}",
    "T keep<T : value>(T xValue) { return (xValue; } void main() { keep(1); }",
    "void main() { return 1 " + "x" * 800 + "; }",
    "void main() { string s = " + chr(96) + "first\n$" + "{1 + }" + chr(96) + "; }",
    'void main() { "abc".count(); }',
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("candidate", "reference", "save"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    folder = args.save.resolve()
    folder.mkdir(parents=True)
    src, output = folder / "main.meo", folder / "program.c"

    def emit(binary, text):
        src.write_bytes(text.encode("utf8"))
        result = subprocess.run([binary.resolve(), "--emit-c", src, output], cwd=folder,
                                capture_output=True, timeout=30)
        return result.returncode, result.stdout, result.stderr

    good = "void main() {}"
    if emit(args.candidate, good) != (0, b"", b"") or not output.stat().st_size:
        raise RuntimeError("initial emit failed")
    saved = output.read_bytes()
    for i, text in enumerate(CASES):
        expected = emit(args.reference, text)
        if expected[0] != 1 or not expected[2] or output.read_bytes() != saved:
            raise RuntimeError(("reference", i, expected))
        actual = emit(args.candidate, text)
        (folder / f"{i}.stderr").write_bytes(actual[2])
        if actual != expected or output.read_bytes() != saved:
            raise RuntimeError(("candidate", i, actual, expected))
    if emit(args.candidate, good) != (0, b"", b"") or output.read_bytes() != saved:
        raise RuntimeError("accepted output changed after errors")
    print(f"PASS {len(CASES)} identical CLI rejections and preserved output")


if __name__ == "__main__":
    main()
