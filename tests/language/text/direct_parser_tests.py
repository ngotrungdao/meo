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

    program = 'void main() {\n    int8 resultValue =\n        "128"\n        .parseInt8();\n}'
    errors = []
    for tool in ([reference.resolve()] if reference else []) + [compiler]:
        build(tool, program)
        result = subprocess.run([exe], cwd=root, capture_output=True, timeout=30)
        assert result.returncode == 1 and b"ConversionError" in result.stderr, result
        # The adapter throws in std.text. The caller frame names the active
        # declaration, which starts two lines before the method token.
        unit = library / "text/src/text/parse_integer.meo"
        line = next(i for i, source in enumerate(unit.read_text().splitlines(), 1)
                    if "tryToInt8() ?? throw ConversionError()" in source)
        frames = result.stderr.decode().replace("\\", "/").splitlines()
        assert frames[0].endswith(f"parse_integer.meo:{line}"), frames
        assert "at parseInt8 (" in frames[1] and frames[1].endswith(f"parse_integer.meo:{line})"), frames
        assert "at main (" in frames[2] and frames[2].endswith("main.meo:2)"), frames
        errors.append(result.stderr)
    assert errors[0] == errors[-1], errors

    lines = ["import std.text as t;", "exception Wrong {}", "void main() {"]
    for kind, sample in PARSERS.items():
        for direct in (True, False):
            def call(name, value):
                return (f'"{value}".{name}{kind}()' if direct and name == "parse" else
                        f't.{name}{kind}("{value}")')
            ok, maybe = call("parse", sample), call("tryParse", sample)
            bad, missing = call("parse", ""), call("tryParse", "")
            index = len(lines)
            lines += [f"t.Parse{kind}Result parsed{index} = {maybe};",
                      f"t.Parse{kind}Result missing{index} = {missing};",
                      f"if (!parsed{index}.success || parsed{index}.value != {ok} || missing{index}.success) "
                      "{ throw Wrong(); }",
                      f"try {{ {bad}; throw Wrong(); }} catch (ConversionError errorValue{len(lines)}) {{}}"]
    build(compiler, "\n".join(lines + ["}"]))
    run(root, exe, expected="")

    # Force a heap-backed input. Neither spelling should clone its storage.
    build(compiler, """import std.text as t;
exception Wrong {}
void main() {
    string s = "0".repeat(1024);
    t.ParseUInt64Result parsed = t.tryParseUInt64(s);
    if (s.parseInt8() != 0 || !parsed.success || parsed.value != 0) { throw Wrong(); }
}""")
    run(root, exe, expected="")
    assert len(allocation_sites(exe, root)) == 1, "only repeat should allocate"
    sweep_utf8_allocations(exe, root, "owned parser input")
    unit = library / "text/src/text/parse_integer.meo"
    original = unit.read_text()
    unit.write_text(original.replace("return valueData.tryToInt8() ?? throw ConversionError();", "return 42;"))
    adapter = library / "text/src/text/api.meo"
    original_adapter = adapter.read_text()
    adapter.write_text(original_adapter.replace("return ParseInt8Result(present != 0, narrowed);",
                                                "return ParseInt8Result(present != 0, 42);"))
    build(compiler, """import std.text as t;
exception Wrong {}
void main() {
    t.ParseInt8Result result = t.tryParseInt8("1");
    if ("1".parseInt8() != 42 || !result.success || result.value != 42) { throw Wrong(); }
}""")
    run(root, exe, expected="")
    unit.write_text(original)
    adapter.write_text(original_adapter)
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
