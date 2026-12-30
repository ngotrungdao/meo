"""Check the Unicode 17 UCD files NormalizationTest.txt and WordBreakTest.txt."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import shutil
import struct
import sys
import subprocess
import tempfile

FIX = TESTS


def verify_generated(data, tmp):
    """Regenerate into a disposable tree, never into the checkout."""
    repo = FIX.parent
    dest = tmp / "stdlib/text/native/unicode"
    dest.mkdir(parents=True)
    scripts = tmp / "scripts"
    scripts.mkdir()
    for name in ("generate_unicode_case.py", "generate_unicode_extensions.py"):
        script = shutil.copy2(repo / "scripts" / name, scripts)
        subprocess.run([sys.executable, script, data.resolve()], check=True)
    for name in ("unicode_case_data.h", "combining.h", "word_data.h", "normalization_data.h"):
        expected = repo / "stdlib/text/native/unicode" / name
        assert (dest / name).read_bytes() == expected.read_bytes(), name
    print("PASS four byte-identical Unicode headers")


def records(data):
    yield 0, b"a\0e\xcc\x81", b"a\0\xc3\xa9"
    for line in (data / "NormalizationTest.txt").read_text(encoding="utf8").splitlines():
        line = line.partition("#")[0].strip()
        if not line or line.startswith("@"):
            continue
        cols = ["".join(chr(int(x, 16)) for x in field.split()).encode() for field in line.split(";")[:5]]
        for mode, targets in enumerate(((1, 1, 1, 3, 3), (2, 2, 2, 4, 4), (3,) * 5, (4,) * 5)):
            for value, target in zip(cols, targets):
                yield mode, value, cols[target]
    for line in (data / "WordBreakTest.txt").read_text(encoding="utf8").splitlines():
        parts = line.partition("#")[0].split()
        if parts:
            yield 4, "".join(chr(int(x, 16)) for x in parts[1::2]).encode(), bytes(x == "÷" for x in parts[:-1:2])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("cc", type=Path)
    parser.add_argument("data", type=Path)
    parser.add_argument("--verify-generated", action="store_true",
                        help="Rebuild tables from a complete flattened UCD and license.txt")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        if args.verify_generated:
            verify_generated(args.data, tmp)

        def compile_source(src, probe):
            subprocess.run([args.compiler.resolve(), "--emit-c", src, tmp / "program.c"], check=True)
            exe = tmp / "probe.exe"
            subprocess.run([args.cc.resolve(), "-std=gnu11", "-I", tmp, probe, "-o", exe, "-lm"], check=True)
            return exe

        src = tmp / "single.meo"
        for method, tables in (("toUpper()", (1, 0, 0)), ('toLowerLocale("tr")', (1, 0, 0)),
                               ("toTitleWords()", (1, 1, 0)), ("normalizeNFC()", (0, 0, 1))):
            src.write_text('void main() { "a".' + method + '; }\n')
            exe = compile_source(src, tmp / "program.c")
            text = (tmp / "program.c").read_text(encoding="utf8")
            assert tuple(t in text for t in ("meo_case_upper[]", "meo_word_property[]", "meo_decomp[]")) == tables, method
            subprocess.run([exe], check=True)
        exe = compile_source(FIX / "language/text/runtime/unicode_case_queries.meo", FIX / "language/text/providers/unicode_case_probe.c")
        subprocess.run([exe], check=True)
        exe = compile_source(FIX / "language/text/runtime/unicode_extensions.meo", FIX / "language/text/providers/unicode_conformance.c")
        with tempfile.TemporaryFile() as stream:
            count = 0
            for mode, source, expected in records(args.data):
                stream.write(bytes([mode]))
                for value in (source, expected):
                    stream.write(struct.pack("=I", len(value)) + value)
                count += 1
            assert count > 400000
            stream.seek(0)
            output = subprocess.check_output([exe], stdin=stream, text=True)
            assert output.strip() == f"PASS {count} Unicode checks"
            print(output.strip())


if __name__ == "__main__":
    main()
