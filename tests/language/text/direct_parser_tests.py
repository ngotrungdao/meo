"""Exercise shared parser declarations, package replacement and throw sites."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import subprocess
import tempfile

from tests.stdlib.packages.package_independence_tests import run
from tests.language.classes.string_method_tests import PARSERS
from tests.support.test_support import allocation_sites, sweep_utf8_allocations


def check(root, installed, cc, sanitize, reference):
    compiler = Path(shutil.copy2(installed, root))
    library = root / "stdlib"
    shutil.copytree(installed.parent / "stdlib", library)
    shutil.copy2((TESTS / "memory/allocations/providers/allocation_probe.c"), root)
    src, out, exe = root / "main.meo", root / "program.c", root / "probe.exe"
    flags = ["-fsanitize=address", "-g"] if sanitize else []

    def build(tool, program):
        src.write_text(program, encoding="utf-8")
        run(root, tool, "--emit-c", src, out)
        run(root, cc, "-std=c99", "-O1", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
            *flags, "allocation_probe.c", "-lm", "-o", exe)

    program = 'void main() {\n    int8 v_result =\n        "128"\n        .parseInt8();\n}'
    errors = []
    for tool in ([reference.resolve()] if reference else []) + [compiler]:
        build(tool, program)
        result = subprocess.run([exe], cwd=root, capture_output=True, timeout=30)
        assert result.returncode == 1 and b"ConversionError" in result.stderr, result
        assert b"main.meo:4" in result.stderr, result.stderr
        errors.append(result.stderr)
    assert errors[0] == errors[-1], errors

    lines = ["import std.text as t;", "exception Wrong {}", "void main() {"]
    for kind, sample in PARSERS.items():
        for direct in (True, False):
            def call(name, value):
                return (f'"{value}".{name}{kind}()' if direct else
                        f't.{name}{kind}("{value}")')
            ok, maybe = call("parse", sample), call("tryParse", sample)
            bad, missing = call("parse", ""), call("tryParse", "")
            lines += [f"if ({maybe} == null || ({maybe} ?? {ok}) != {ok} || {missing} != null) "
                      "{ throw Wrong(); }",
                      f"try {{ {bad}; throw Wrong(); }} catch (ConversionError v_error{len(lines)}) {{}}"]
    build(compiler, "\n".join(lines + ["}"]))
    run(root, exe, expected="")

    # Force a heap-backed input. Neither spelling should clone its storage.
    build(compiler, """exception Wrong {}
void main() {
    string v_s = "0".repeat(1024);
    if (v_s.parseInt8() != 0 || (v_s.tryParseUInt64() ?? 1) != 0) { throw Wrong(); }
}""")
    run(root, exe, expected="")
    assert len(allocation_sites(exe, root)) == 1, "only repeat should allocate"
    sweep_utf8_allocations(exe, root, "owned parser input")
    unit = library / "text/src/text/parse_integer.meo"
    original = unit.read_text()
    unit.write_text(original.replace("return v_value.tryToInt8();", "return 42;"))
    build(compiler, """import std.text as t;
exception Wrong {}
void main() {
    if ("1".parseInt8() != 42 || (t.tryParseInt8("1") ?? 0) != 42) { throw Wrong(); }
}""")
    run(root, exe, expected="")
    unit.write_text(original)
    index = library / "default-bindings.toml"
    saved = out.read_bytes()
    index.write_text(index.read_text().replace('parseInt8 = "parse_integer"',
                                               'parseInt8 = "../parse_integer"'))
    run(root, compiler, "--emit-c", src, out, error="invalid standard default binding index")
    assert out.read_bytes() == saved
    print("PASS 24 parser spellings, method and qualified calls, replacement and throw site")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--reference", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp), args.compiler.resolve(), args.cc.resolve(), args.sanitize, args.reference)
