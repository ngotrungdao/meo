"""Verify Unicode package bodies, dependency selection and sink cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import tempfile

from tests.stdlib.packages.package_independence_tests import run
from tests.support.test_support import sweep_utf8_allocations


# Arguments include the receiver. Keep title casing distinct from word casing.
CASES = {
    "toLower": ('"ΟΣ"', '"ος"'),
    "toUpper": ('"ß"', '"SS"'),
    "toTitle": ('"hello"', '"HELLO"'),
    "toLowerLocale": ('"I", "tr"', '"ı"'),
    "toUpperLocale": ('"i", "az"', '"İ"'),
    "toTitleWords": ('"ßETA hI"', '"Sseta Hi"'),
    "toTitleWordsLocale": ('"izMİR", "tr"', '"İzmir"'),
    "equalFold": ('"Straße", "STRASSE"', 'true'),
    "normalizeNFC": ('"é"', '"é"'),
    "normalizeNFD": ('"é"', '"é"'),
    "normalizeNFKC": ('"ﬁ①"', '"fi1"'),
    "normalizeNFKD": ('"ﬁé"', '"fié"'),
}


def check(root, installed, cc, sanitize):
    compiler = Path(shutil.copy2(installed, root))
    library = root / "stdlib"
    shutil.copytree(installed.parent / "stdlib", library)
    shutil.copy2((TESTS / "memory/allocations/providers/allocation_probe.c"), root)
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    for replace in (False, True):
        lines = ['import std.text as t;', 'exception Wrong {}', 'void main() {']
        for name, (arguments, expected) in CASES.items():
            if replace:
                path = library / "text/src/text" / (name + ".meo")
                signature = path.read_text().split("public ")[1].split("{")[0]
                expected = "false" if expected == "true" else f'"changed-{name}"'
                path.write_text(f'module text; public {signature}{{ return {expected}; }}')
            receiver, _, args = arguments.partition(", ")
            lines.append(f'if ({receiver}.{name}({args}) != {expected} || '
                         f't.{name}({arguments}) != {expected}) {{ throw Wrong(); }}')
        if not replace:
            lines += ['string inputValue = "ﬁé".repeat(513);',
                      'string savedValue = inputValue.normalizeNFKD().toUpper();',
                      'if (savedValue != "FIÉ".repeat(513) || inputValue.byteLength() != 2565) '
                      '{ throw Wrong(); }']
        src.write_text("\n".join(lines + ["}"]), encoding="utf-8")
        run(root, compiler, "--emit-c", src, out)
        flags = ["-fsanitize=address", "-g"] if sanitize else []
        run(root, cc, "-std=c99", "-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
            *flags, "allocation_probe.c", "-lm", "-o", exe)
        run(root, exe, expected="")
        code = out.read_text()
        assert "meo_text_workspace(" not in code
        for table in ("meo_case_upper[]", "meo_word_property[]", "meo_decomp[]"):
            assert (table in code) != replace, table
        if not replace:
            sweep_utf8_allocations(exe, root, "Unicode output and scratch")
    print("PASS 12 Unicode methods, qualified calls and replacement")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp), args.compiler.resolve(), args.cc.resolve(), args.sanitize)
