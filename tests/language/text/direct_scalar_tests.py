"""Both spellings must execute the installed Meo body with no per-call copy."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import tempfile

from tests.stdlib.packages.package_independence_tests import run
from tests.support.test_support import run_command, sweep_utf8_allocations


# Receiver is "猫😀猫😀". Positions are scalar indices.
CASES = {
    "contains": ('"😀猫"', "true"),
    "containsAny": ('"x猫"', "true"),
    "containsRune": ("128512", "true"),
    "startsWith": ('"猫"', "true"),
    "endsWith": ('"😀"', "true"),
    "indexOf": ('"😀"', "1"),
    "lastIndexOf": ('"😀"', "3"),
    "compare": ('"猫"', "1"),
    "codePointCount": ("", "4"),
}


def check(root, installed, cc, sanitize):
    compiler = Path(shutil.copy2(installed, root))
    library = root / "stdlib"
    shutil.copytree(installed.parent / "stdlib", library)
    shutil.copy2((TESTS / "memory/allocations/providers/allocation_probe.c"), root)
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    for replace in (False, True):
        lines = ['import std.text as t;', 'exception Wrong {}', 'void main() {',
                 'string v_s = "猫😀".repeat(2);']
        for name, (arg, expected) in CASES.items():
            if replace:
                expected = "false" if expected == "true" else "123"
                path = library / "text/src/text" / (name + ".meo")
                signature = path.read_text().split("public ")[1].split("{")[0]
                path.write_text(f"module text; public {signature}{{ return {expected}; }}")
            args = "v_s, " + arg if arg else "v_s"
            lines.append(f"if (v_s.{name}({arg}) != {expected} || "
                         f"t.{name}({args}) != {expected}) {{ throw Wrong(); }}")
        if not replace:
            lines.extend(['if (v_s.containsRune(55296) || v_s.containsRune(-1) || '
                          'v_s.containsRune(1114112)) { throw Wrong(); }',
                          'if (v_s.indexOf("") != 0 || v_s.lastIndexOf("") != 4 || '
                          'v_s.indexOf("z") != -1 || v_s.compare(v_s) != 0) { throw Wrong(); }'])
        src.write_text("\n".join(lines + ["}"]), encoding="utf-8")
        run(root, compiler, "--emit-c", src, out)
        flags = ["-fsanitize=address", "-g"] if sanitize else []
        run(root, cc, "-std=c99", "-O2", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
            *flags, "allocation_probe.c", "-lm", "-o", exe)
        status, report = run_command([exe, "count"], root)
        assert status == 0, report
        if not replace:
            assert report == "allocation attempts 1", report
            sweep_utf8_allocations(exe, root, "scalar receiver")
        else:
            assert "meo_text_contains(" not in out.read_text()
    print("PASS nine scalar methods and qualified calls, package replacement, one input allocation")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), args.compiler.resolve(), args.cc.resolve(), args.sanitize)
