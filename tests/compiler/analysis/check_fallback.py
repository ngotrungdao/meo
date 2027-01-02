"""Check dead V1 calls and live failures with no installed stdlib."""

from pathlib import Path
import argparse
import shutil
import subprocess
import tempfile


def emit(compiler, source, output):
    return subprocess.run([str(compiler), "--emit-c", str(source), str(output)],
                          capture_output=True, text=True, timeout=30)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = root / args.compiler.name
        shutil.copy2(args.compiler.resolve(), compiler)
        source, output = root / "main.meo", root / "main.c"
        source.write_text('void main() { int64 bytesValue = "é猫".byteLength(); }', encoding="utf-8")
        result = emit(compiler, source, output)
        assert result.returncode == 0, result.stderr
        assert b"meo_string_byte_length(" in output.read_bytes()
        source.write_text('void dormant() { "a".contains("b"); } void main() {}', encoding="utf-8")
        result = emit(compiler, source, output)
        assert result.returncode == 0, result.stderr
        before = output.read_bytes()
        assert b"meo_text_contains(" not in before
        source.write_text('void main() { "a".contains("b"); }', encoding="utf-8")
        result = emit(compiler, source, output)
        assert result.returncode != 0 and result.stderr, result
        assert output.read_bytes() == before
    print("PASS intrinsic byteLength and dead contains without stdlib; live provider failure preserves output")


if __name__ == "__main__":
    main()
