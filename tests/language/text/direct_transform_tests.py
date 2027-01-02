"""Check owned transformation results, fault cleanup and package replacement."""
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


CASES = {
    "slice": ("1, 3", "猫🙂"),
    "trim": ("", "猫🙂"),
    "trimSpace": ("", "猫🙂"),
    "trimPrefix": ('" 猫"', "🙂 "),
    "trimSuffix": ('"🙂 "', " 猫"),
    "trimChars": ('" 猫"', "🙂"),
    "trimLeft": ('" 猫"', "🙂 "),
    "trimRight": ('" 🙂"', " 猫"),
    "replace": ('" ", "x", 1', "x猫🙂 "),
    "replaceAll": ('"", "."', ". .猫.🙂. ."),
    "repeat": ("2", " 猫🙂  猫🙂 "),
}


def check(root, installed, cc, sanitize):
    compiler = Path(shutil.copy2(installed, root))
    library = root / "stdlib"
    shutil.copytree(installed.parent / "stdlib", library)
    shutil.copy2((TESTS / "memory/allocations/providers/allocation_probe.c"), root)
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    for replace in (False, True):
        lines = ['import std.text as t;', 'exception Wrong {}', 'void main() {',
                 'string s = " 猫🙂 " + "";']
        for name, (arguments, expected) in CASES.items():
            if replace:
                path = library / "text/src/text" / (name + ".meo")
                signature = path.read_text().split("public ")[1].split("{")[0]
                expected = "changed-" + name
                path.write_text(f'module text; public {signature}{{ return "{expected}"; }}')
            args = "s, " + arguments if arguments else "s"
            lines.append(f'if (s.{name}({arguments}) != "{expected}" || '
                         f't.{name}({args}) != "{expected}") {{ throw Wrong(); }}')
        if not replace:
            lines.extend(['s = s.trim().repeat(513);',
                          'if (s.byteLength() != 3591 || !s.endsWith("猫🙂")) { throw Wrong(); }',
                          's = s.replaceAll("猫", "abcd");',
                          'if (s.byteLength() != 4104 || !s.startsWith("abcd🙂")) { throw Wrong(); }'])
        src.write_text("\n".join(lines + ["}"]), encoding="utf-8")
        run(root, compiler, "--emit-c", src, out)
        flags = ["-fsanitize=address", "-g"] if sanitize else []
        run(root, cc, "-std=c99", "-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
            *flags, "allocation_probe.c", "-lm", "-o", exe)
        run(root, exe, expected="")
        if replace:
            assert "meo_sink_open" not in out.read_text()
        else:
            sweep_utf8_allocations(exe, root, "transformations")
            src.write_text("""import std.native;
exception Wrong {}
void main() {
    own NativeBuffer dataOwner = new NativeBuffer(3);
    dataOwner[0] = 32; dataOwner[1] = 0; dataOwner[2] = 32;
    string zeroValue = dataOwner.readUtf8(0, 3).trimSpace();
    string savedValue = zeroValue.repeat(1025);
    if (zeroValue.byteLength() != 1 || savedValue.byteLength() != 1025 ||
        savedValue.slice(512, 514).replaceAll(zeroValue, "猫") != "猫猫") { throw Wrong(); }
    try { savedValue = "abc".repeat(9223372036854775807); }
    catch (OutOfMemoryException errorValue) {
        if (savedValue.count(zeroValue) != 1025) { throw Wrong(); }
        return;
    }
    throw Wrong();
}""", encoding="utf-8")
            run(root, compiler, "--emit-c", src, out)
            run(root, cc, "-std=c99", "-O2", "-DMEO_RUNTIME_VALIDATE",
                *flags, "allocation_probe.c", "-lm", "-o", exe)
            run(root, exe, expected="")
    print("PASS 11 direct transformations, both spellings and package replacement")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp), args.compiler.resolve(), args.cc.resolve(), args.sanitize)
