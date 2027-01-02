"""Compare V1 trim rejection text and source locations across revision pairs."""

from pathlib import Path
import argparse
import shutil
import subprocess
import tempfile


CASES = (
    '"a".trim(1)', '"a".trimSpace(1)', '"a".trim<int64>()',
    '"a".trimSpace(unusedValue = "x")', 'textValue2?.trim()', 'textValue2.trimSpace()'
)


def emit(compiler, source, output):
    return subprocess.run([str(compiler), "--emit-c", str(source), str(output)],
                          capture_output=True, text=True, timeout=30)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        source = root / "main.meo"
        compilers = []
        for label, path in (("reference", args.reference.resolve()),
                            ("candidate", args.candidate.resolve())):
            home = root / label
            home.mkdir()
            executable = home / path.name
            shutil.copy2(path, executable)
            shutil.copytree(path.parent / "stdlib", home / "stdlib")
            compilers.append((executable, home / "output.c"))
        source.write_text('void main() {}', encoding="utf-8")
        for compiler, output in compilers:
            result = emit(compiler, source, output)
            assert result.returncode == 0, result.stderr
        before = [output.read_bytes() for _, output in compilers]
        for call in CASES:
            source.write_text('void main() { string? textValue2 = null; ' + call + '; }', encoding="utf-8")
            errors = []
            for (compiler, output), stable in zip(compilers, before):
                result = emit(compiler, source, output)
                assert result.returncode != 0 and result.stderr, (call, result.stderr)
                assert output.read_bytes() == stable
                errors.append(result.stderr)
            assert errors[0] == errors[1], (call, errors)
    print(f"PASS {len(CASES)} exact V1 trim diagnostics and prior-output checks")


if __name__ == "__main__":
    main()
