"""Check private textcase selection and declared helper validation."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def emit(compiler, source, generated, body):
    source.write_text("void main() { " + body + " }", encoding="utf-8")
    return subprocess.run([compiler, "--emit-c", source, generated],
                          capture_output=True, text=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = root / installed.name
        shutil.copy2(installed, compiler)
        shutil.copytree(installed.parent / "stdlib", root / "stdlib")
        source, generated = root / "main.vo4", root / "main.c"
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        code = generated.read_text(encoding="utf-8")
        assert "vo_case_upper[]" in code and "vo_word_property[]" not in code
        assert "vo_decomp[]" not in code
        before = generated.read_bytes()
        manifest = root / "stdlib/textcase/vo4.toml"
        original = manifest.read_text(encoding="utf-8")
        assert original.count('"vo_text_to_upper"') >= 2
        manifest.write_text(original.replace('"vo_text_to_upper", ', ""), encoding="utf-8")
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode != 0 and "missing native helper" in result.stderr
        assert generated.read_bytes() == before
        manifest.write_text(original, encoding="utf-8")
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        index = root / "stdlib/default-bindings.toml"
        indexed = index.read_text(encoding="utf-8")
        missing = indexed.replace('toUpper = "std.text"\n', "").replace('toUpper = "case"\n', "")
        assert missing != indexed
        index.write_text(missing, encoding="utf-8")
        stable = generated.read_bytes()
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode != 0 and "missing installed default declaration" in result.stderr
        assert generated.read_bytes() == stable
        index.write_text(indexed, encoding="utf-8")
        result = emit(compiler, source, generated, '"a".toUpper();')
        assert result.returncode == 0, result.stderr
        result = emit(compiler, source, generated, '" a ".trim();')
        assert result.returncode == 0, result.stderr
        code = generated.read_text(encoding="utf-8")
        assert "vo_case_upper[]" not in code and "vo_word_property[]" not in code
        assert "vo_decomp[]" not in code
    print("PASS private textcase helper validation, omission and restoration")


if __name__ == "__main__":
    main()
