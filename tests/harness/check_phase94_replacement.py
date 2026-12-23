"""Replace and restore the selected trim adapter without rebuilding the compiler."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


def emit(compiler, cc, root, expected):
    source, generated, executable = (root / name for name in ("main.vo4", "main.c", "main-check"))
    source.write_text('exception Wrong {} void main() { string v_a = " x ".trim(); '
                      'string v_b = " y ".trimSpace(); '
                      f'if (v_a != "{expected}x{expected}" || '
                      f'v_b != "{expected}y{expected}") {{ throw Wrong(); }} }}', encoding="utf-8")
    result = subprocess.run([compiler, "--emit-c", source, generated], capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    code = generated.read_text(encoding="utf-8")
    assert code.count("static void vo_text_trim_into(") == 1
    assert "static void vo_text_trim(" not in code
    subprocess.run([cc, "-std=c99", generated, "-lm", "-o", executable],
                   capture_output=True, text=True, check=True)
    subprocess.run([executable], capture_output=True, text=True, check=True)
    return generated.read_bytes()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = root / installed.name
        shutil.copy2(installed, compiler)
        shutil.copytree(installed.parent / "stdlib", root / "stdlib")
        native = root / "stdlib/text/native/operations.h"
        original = native.read_text(encoding="utf-8")
        old = "vo_text_trim_edges(result->slot, text, NULL, 1, 1);"
        new = "vo_text_append_range(result->slot, text, 0, text.length);"
        assert original.count(old) == 1
        first = emit(compiler, args.cc.resolve(), root, "")
        native.write_text(original.replace(old, new), encoding="utf-8")
        second = emit(compiler, args.cc.resolve(), root, " ")
        assert first != second
        native.write_text(original, encoding="utf-8")
        third = emit(compiler, args.cc.resolve(), root, "")
        assert old in third.decode(), "restored implementation was not emitted"
        assert new not in third.decode(), "replacement implementation remained live"
    print("PASS one selected trim adapter, no dead implementation, replacement/restoration")


if __name__ == "__main__":
    main()
