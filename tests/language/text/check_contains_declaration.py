"""Exercise installed string.contains declarations with one compiler binary."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


PROGRAM = 'void main() { bool resultValue = "a".contains("a"); }\n'
DECLARATION = ('module text;\npublic bool contains(string receiverValue, string patternValue) '
               '{ return receiverValue.contains(patternValue); }\n')


def emit(compiler: Path, source: Path, output: Path):
    return subprocess.run([str(compiler), "--emit-c", str(source), str(output)],
                          capture_output=True, text=True, timeout=30)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = root / installed.name
        shutil.copy2(installed, compiler)
        shutil.copytree(installed.parent / "stdlib", root / "stdlib")
        declaration = root / "stdlib/text/src/text/search.meo"
        index = root / "stdlib/default-bindings.toml"
        source, output = root / "main.meo", root / "main.c"
        source.write_text(PROGRAM, encoding="utf-8")
        assert declaration.read_text(encoding="utf-8").strip()
        result = emit(compiler, source, output)
        assert result.returncode == 0, result.stderr
        before = output.read_bytes()

        cases = [
            (index, index.read_text(encoding="utf-8") + '\n[native.string]\n',
             "invalid standard default binding index"),
            (index, index.read_text(encoding="utf-8") + '\n[native.string]\ncontains = "meo_text_contains"\n',
             "invalid standard default binding index"),
            (declaration, DECLARATION.replace("public bool", "public int64").replace(
                "return receiverValue.contains(patternValue)", "return 1"), "requires its public typed function"),
            (declaration, DECLARATION.replace("string patternValue", "int64 patternValue").replace(
                "receiverValue.contains(patternValue)", "true"), "has an incompatible parameter"),
            (declaration, DECLARATION + '\npublic bool contains(string aValue) { return true; }\n',
             "conflicting std.text"),
            (index, index.read_text(encoding="utf-8") + 'effects = ["atomic_safe"]\n',
             "invalid standard default binding index"),
            (index, index.read_text(encoding="utf-8").replace("std.text", "std.textcase"),
             "invalid standard default binding index"),
            (declaration, declaration.read_text(encoding="utf-8").replace(
                "return meo_text_contains(", "return missingContains("), "unknown callable function"),
        ]
        for path, replacement, expected in cases:
            saved = path.read_text(encoding="utf-8")
            path.write_text(replacement, encoding="utf-8")
            result = emit(compiler, source, output)
            assert result.returncode != 0 and expected in result.stderr, (
                path, replacement, result.returncode, result.stderr)
            assert output.read_bytes() == before, "failed build changed prior C output"
            path.write_text(saved, encoding="utf-8")
        saved = declaration.read_bytes()
        declaration.unlink()
        result = emit(compiler, source, output)
        assert result.returncode != 0 and "cannot read std.text search declaration" in result.stderr
        assert output.read_bytes() == before
        declaration.write_bytes(saved)
        result = emit(compiler, source, output)
        assert result.returncode == 0 and output.read_bytes() == before, result.stderr
    print("PASS typed contains declaration, invalid cases, output preservation and restoration")


if __name__ == "__main__":
    main()
