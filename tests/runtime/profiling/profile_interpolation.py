"""Compare immutable interpolation with two disposable revision 42 controls."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import re
from statistics import median
import subprocess
import tempfile

from tests.interop.bindings.check_scalar_bindings import FIXTURES, emit


def controls(code):
    # These substitutions are only for the fixed, valid phase96_build fixture.
    marker = "start < s->out->length && !meo_string_valid_utf8("
    assert code.count(marker) == 1
    yield "no-scan", code.replace(marker, "0 && " + marker)
    pattern = r"MEO_SINK_CALL\(&([\w]+), meo_text_template_(start|text|finish)\(&meo_sink(?:, meo_text_span\((\w+)\))?\)\);"

    def direct(match):
        out, role, value = match.groups()
        if role == "text":
            return f"meo_string_append(&{out}, {value});"
        return ""

    inline, count = re.subn(pattern, direct, code)
    assert count == 4
    yield "direct", inline


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, type=Path)
    parser.add_argument("--baseline", required=True, type=Path)
    parser.add_argument("--previous", required=True, type=Path)
    parser.add_argument("--compiler", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        src = root / "program.c"
        exe = root / "test.exe"
        for name, tool in [("39", args.baseline), ("42", args.previous), ("current", args.compiler)]:
            emit(tool.resolve(), FIXTURES / "language/expressions/runtime/phase96_build.meo", src)
            code = src.read_text(encoding="utf-8")
            cases = [(name, code)]
            if name == "42":
                cases.extend(controls(code))
            for label, body in cases:
                src.write_text(body, encoding="utf-8")
                subprocess.run([args.cc, "-std=c99", "-O2", "-DTEMPLATE_ONLY", "-I", root,
                                FIXTURES / "compiler/analysis/providers/phase96_profile.c", "-lm", "-o", exe], check=True)
                rows = subprocess.check_output([exe], text=True, timeout=90).splitlines()
                for kind in ("tiny", "ascii", "utf8"):
                    times = [float(row.split()[-1]) for row in rows
                             if row.startswith(f"time template {kind} ")]
                    assert len(times) == 5
                    print("PASS", label, kind, median(times), "us", flush=True)


if __name__ == "__main__":
    main()
