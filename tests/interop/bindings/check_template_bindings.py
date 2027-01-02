"""Test V1 template selection, package policy and scoped failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import subprocess
import tempfile

from tests.interop.bindings.check_scalar_bindings import emit, measure
from tests.runtime.cases.run_runtime_cases import FIXTURES, audit_allocations


def check_forwarding(tool, cc, root, header, body):
    src, out, exe = root / "forward.meo", root / "program.c", root / "forward.exe"
    source = 'exception Wrong {} void main() { string s = "\u00e9"; string tValue = `${s}`;'
    append = "out->append(out->context, part.bytes, part.length);"
    invalid = r'out->append(out->context, "\xff", 1);'
    # Observe validation calls in disposable generated C, independent of timing.
    for replacement, scans, rejected in [
        (append, 0, False),
        (append + append, 0, False),
        (append.replace("part.length", "1"), 1, True),
        (r'out->append(out->context, "\xff\xff", 2);', 1, True),
        (invalid + append, 1, True),
        (append + invalid, 1, True),
        (r'out->append(out->context, "\xc3", 1); out->append(out->context, "\xa9", 1);', 1, False),
    ]:
        expected_value = "s + s" if replacement == append + append else "s"
        src.write_text(source + "if (tValue != " + expected_value + ") { throw Wrong(); } }",
                       encoding="utf-8")
        header.write_text(body.replace(append, replacement), encoding="utf-8")
        emit(tool, src, out)
        code = out.read_text(encoding="utf-8")
        marker = "start < s->out->length && !meo_string_valid_utf8("
        assert code.count(marker) == 1
        observed = 'start < s->out->length && (fputs("scan\\n", stderr), 1) && !meo_string_valid_utf8('
        out.write_text(code.replace(marker, observed), encoding="utf-8")
        subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root,
                        FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe], check=True)
        run = subprocess.run([exe], capture_output=True, text=True, timeout=15)
        expected = "scan\n" * scans + ("MEO invalid native UTF-8 string result\n" if rejected else "")
        assert run.returncode == int(rejected) and run.stderr == expected, (replacement, run)
    header.write_text(body, encoding="utf-8")
    print("PASS forwarded spans, partial spans, malformed replacements and split UTF-8")


def check(tool, cc, root):
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    for expression, roles in [
        ('"plain"', set()),
        ('``', {"start", "finish"}),
        ('`literal`', {"start", "literal", "finish"}),
        ('`${null}`', {"start", "null", "finish"}),
        ('`${textValue2}${7}`', {"start", "text", "finish"}),
    ]:
        src.write_text('void dead() { string s = `${false}`; } '
                       'void main() { string textValue2 = "x"; string outValue = ' + expression + '; }')
        emit(tool, src, out)
        code = out.read_text(encoding="utf-8")
        for name in ("start", "finish", "literal", "text", "null"):
            assert ("meo_text_template_" + name + "(" in code) == (name in roles), expression
        assert ("meo_text_append_int(" in code) == ("${7}" in expression)
        assert "meo_text_append_bool(" not in code

    library = root / "stdlib"
    index = library / "default-bindings.toml"
    unit = library / "text/src/text/template.meo"
    for path, old, new in [
        (index, "std.text.template", "std.text.format_scalar"),
        (index, "std.text.template", "std.textcase.template"),
        (index, "std.text.template", "std.text.missing"),
        (index, "std.text.template", "std.text.search"),
        (unit, "// meo:binding start", "// meo:binding finish"),
        (unit, "// meo:binding text", "// meo:binding literal"),
        (unit, "// meo:binding finish", "void late() {}"),
        (unit, "atomic_safe", ""),
        (unit, "c_in string", "int64"),
    ]:
        saved = path.read_text(encoding="utf-8")
        assert old in saved
        path.write_text(saved.replace(old, new), encoding="utf-8")
        emit(tool, src, out, False)
        path.write_text(saved, encoding="utf-8")

    # Force allocations even in normally empty start/finish hooks. Successful
    # construction must retain the prefix across reserve and scratch calls.
    header = library / "text/native/template.h"
    body = header.read_text(encoding="utf-8")
    # Reorder identical signatures before replacing start/finish below.
    saved = unit.read_text(encoding="utf-8")
    module, *roles = saved.strip().split("\n\n")
    unit.write_text("\n\n".join([module, *reversed(roles)]) + "\n", encoding="utf-8")
    check_forwarding(tool, cc, root, header, body)
    body = body.replace("(void)out;", 'if (out->reserve(out->context, 2)) out->append(out->context, "[", 1);', 1)
    body = body.replace("(void)out;", 'if (out->scratch(out->context, 8, 1) && out->scratch(out->context, 64, 1)) out->append(out->context, "]", 1);')
    header.write_text(body.replace('"null", 4', '"none", 4'), encoding="utf-8")
    src.write_text("""
exception Wrong {}
exception Stop {}
class Trace { static int64 nValue = 0; }
int64 step(int64 nValue) { Trace.nValue = Trace.nValue * 10 + nValue; return nValue; }
int64 stop() { throw Stop(); }
void main() {
    try {
        string skip = `${stop()}${step(3)}`;
        throw Wrong();
    } catch (Stop errorValue) { if (Trace.nValue != 0) { throw Wrong(); } }
    try {
        string resultValue = `${step(1)}:abcdefghijklmnopqrstuvwxyz:${null}:${step(2)}`;
        if (resultValue != "[1:abcdefghijklmnopqrstuvwxyz:none:2]") { throw Wrong(); }
    } catch (OutOfMemoryException oom) {
        if (Trace.nValue != 12) { throw Wrong(); }
    }
    if (Trace.nValue != 12) { throw Wrong(); }
}
""")
    emit(tool, src, out)
    subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                    "-I", root, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe], check=True)

    def probe(*arguments):
        result = subprocess.run([exe, *map(str, arguments)], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=15)
        return result.returncode, result.stdout.strip()

    audit_allocations("template reserve, growth and finish", probe, "")
    print("PASS template dependencies, rejected contracts, replacement and evaluation order")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--reference", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        tool = Path(shutil.copy2(args.compiler.resolve(), root))
        shutil.copytree(args.compiler.resolve().parent / "stdlib", root / "stdlib")
        cc = args.cc.resolve()
        if args.reference:
            baseline = root / "baseline"
            baseline.mkdir()
            ref = Path(shutil.copy2(args.reference.resolve(), baseline))
            shutil.copytree(args.reference.resolve().parent / "stdlib", baseline / "stdlib")
            expected = measure(ref, cc, baseline, "phase96_templates")
            assert expected == measure(tool, cc, root, "phase96_templates")
        check(tool, cc, root)


if __name__ == "__main__":
    main()
