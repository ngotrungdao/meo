"""Compare all V1 string rejection diagnostics across matched distributions."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import shutil
import subprocess
import sys
import tempfile


from tests.language.classes.string_method_tests import invalid_calls


def emit(compiler, source, output):
    return subprocess.run([compiler, "--emit-c", source, output], capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        source = root / "main.meo"
        compilers = []
        for name, path in (("v1", args.reference.resolve()), ("package", args.candidate.resolve())):
            folder = root / name
            folder.mkdir()
            compiler = folder / path.name
            shutil.copy2(path, compiler)
            shutil.copytree(path.parent / "stdlib", folder / "stdlib")
            output = folder / "main.c"
            source.write_text("void main() {}", encoding="utf-8")
            result = emit(compiler, source, output)
            assert result.returncode == 0, result.stderr
            compilers.append((compiler, output, output.read_bytes()))
        count = 0
        for call, _ in invalid_calls():
            source.write_text("void main() {\n    string textValue2 = \"\"; own Map<int64,string> inputs = new Map<int64,string>();\n    " + call + ";\n}", encoding="utf-8")
            errors = []
            for compiler, output, stable in compilers:
                result = emit(compiler, source, output)
                assert result.returncode != 0 and result.stderr, (call, result.stderr)
                assert output.read_bytes() == stable, call
                errors.append(result.stderr)
            assert errors[0] == errors[1], (call, errors)
            count += 1
    print(f"PASS {count} exact V1 string diagnostics and prior-output checks")


if __name__ == "__main__":
    main()
