"""Exercise installed provider discovery without rebuilding the compiler."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import re
import shutil
import subprocess
import tempfile


def check_additions(library, unit, emit, output, exe, cc):
    """Keep one compiler and one caller while changing one implementation at a time."""
    index = library / "default-bindings.toml"
    names = ("byteSize", "withMark")
    index.write_text(index.read_text().replace(
        "[default.string]", "[default.string]\n" + "".join(f'{n} = "std.text"\n' for n in names)))
    package = library / "text"
    manifest = package / "meo.toml"
    manifest.write_text(manifest.read_text().replace(
        '"native/operations.h" = [', '"native/operations.h" = ["author_size", "author_mark",'))
    source = package / "src/text"
    (source / "byteSize.meo").write_text("""module text;
extern "C" atomic_safe int64 author_size(c_in string inputValue);
public int64 byteSize(string inputValue) { unsafe { return author_size(inputValue); } }
""")
    (source / "withMark.meo").write_text("""module text;
extern "C" atomic_safe c_out string author_mark(c_in string inputValue);
public string withMark(string inputValue) { unsafe { return author_mark(inputValue); } }
""")
    header = package / "native/operations.h"
    with header.open("a") as stream:
        stream.write("""
// meo:auto
static int64_t author_size(MeoTextSpan input) { return (int64_t)input.length; }
// meo:end
// meo:auto
static void author_mark(const struct meo_string_sink *out, MeoTextSpan input) {
    if (out->append(out->context, input.bytes, input.length))
        out->append(out->context, "!", 1);
}
// meo:end
""")
    caller = ('import std.sample as api; import std.console { print }; '
              'void main() { string textValue2 = "a\u00e9"; print(textValue2.byteSize()); '
              'print(textValue2.withMark()); print(api.answer()); print(textValue2); }')

    def run(size=3, mark="!", answer=42):
        generated = emit(caller)
        subprocess.run([cc, "-std=c99", output, "-lm", "-o", exe], check=True)
        result = subprocess.run([exe], check=True, capture_output=True, timeout=10)
        assert result.stdout.decode().splitlines() == [str(size), "a\u00e9" + mark, str(answer), "a\u00e9"]
        return generated

    original = run()
    for path, old, new, expected in [
        (header, "return (int64_t)input.length;", "return 7;", dict(size=7)),
        (header, 'context, "!", 1', 'context, "?", 1', dict(mark="?")),
        (unit, "return inner.answer();", "return 43;", dict(answer=43)),
    ]:
        saved = path.read_bytes()
        path.write_bytes(saved.replace(old.encode(), new.encode()))
        run(**expected)
        path.write_bytes(saved)
        assert run() == original
    # Force growth and failure after the receiver has been evaluated.
    emit('exception Wrong {} void main() { string s = "abc".repeat(100); '
         'if (s.withMark().byteSize() != 301 || s.byteSize() != 300) { throw Wrong(); } }')
    probe = output.with_name("probe.c")
    shutil.copyfile(TESTS / "memory/allocations/providers/allocation_probe.c", probe)
    subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                    probe, "-lm", "-o", exe], check=True)
    report = subprocess.run([exe, "count"], capture_output=True, text=True, check=True)
    count = int(re.search(r"allocation attempts (\d+)", report.stderr)[1])
    assert count > 0
    for position in range(1, count + 1):
        for mode in ([], ["repeat"]):
            result = subprocess.run([exe, str(position), *mode], capture_output=True, text=True, timeout=10)
            assert result.returncode == 1 and "allocation" in result.stderr.lower(), result
            assert "accounting mismatch" not in result.stderr and "live allocation" not in result.stderr
    print(f"PASS owned extension, {count} single and persistent failures")
    print("PASS counted query, owned transformation and public package replacement and restoration")


def check(compiler, cc, root):
    tool = Path(shutil.copy2(compiler, root))
    library = root / "stdlib"
    shutil.copytree(compiler.parent / "stdlib", library)
    catalog = library / "providers.toml"
    original = catalog.read_text()
    revision = next(line for line in original.splitlines() if line.startswith("stdlib_revision"))
    output, exe = root / "program.c", root / "run.exe"
    (root / "app").mkdir()
    source = root / "app" / "main.meo"
    output.write_bytes(b"existing")

    def emit(program, error=None):
        before = output.read_bytes()
        source.write_text("module app; " + program, encoding="utf-8")
        result = subprocess.run([tool, "--emit-c", source, output], capture_output=True, text=True,
                                cwd=root, timeout=30)
        if error:
            assert result.returncode == 1 and error in result.stderr, (program, result)
            assert output.read_bytes() == before
        else:
            assert result.returncode == 0, result.stderr
            return output.read_bytes()

    def package(name, body, dependencies=""):
        folder = library / name
        module = folder / "src" / name
        module.mkdir(parents=True)
        (folder / "meo.toml").write_text(
            f'[package]\nname="{name}"\nkind="library"\n{revision}\n' + dependencies)
        unit = module / "api.meo"
        unit.write_text(f"module {name}; {body}")
        return unit

    package("inner", "public int64 answer() { return 42; }")
    leaves = [f"extra{i}" for i in range(8)]
    for leaf in leaves:
        package(leaf, "public int64 one() { return 1; }")
    imports = "".join(f"import std.{leaf}; " for leaf in leaves)
    unit = package("sample", imports + "import inner; public int64 answer() { return inner.answer(); }",
                   '[dependencies]\ninner={path="../inner"}\n')
    program = ('import std.sample as api; exception Wrong {} '
               'void main() { if (api.answer() != 42) { throw Wrong(); } }')
    emit(program, "unknown standard module")
    added = original + "\n" + "".join(f'{name} = "all"\n' for name in [*leaves, "sample"])
    catalog.write_text(added)
    standard = emit(program)
    assert emit(program.replace("std.", "builtin.")) == standard
    subprocess.run([cc, "-std=c99", output, "-lm", "-o", exe], check=True)
    subprocess.run([exe], check=True, timeout=10)
    for leaf in ("inner", "textcase"):
        for prefix in ("std", "builtin"):
            emit(f"import {prefix}.{leaf}; void main() {{}}", "unknown standard module")

    local = root / "sample"
    local.mkdir()
    (local / "local.meo").write_text("module sample; public int64 answer() { return 9; }")
    emit("import sample; import std.sample as api; exception Wrong {} "
         "void main() { if (sample.answer() != 9 || api.answer() != 42) { throw Wrong(); } }")
    subprocess.run([cc, "-std=c99", output, "-lm", "-o", exe], check=True)
    subprocess.run([exe], check=True, timeout=10)
    emit("import sample; import inner; void main() {}", "inner")
    check_additions(library, unit, emit, output, exe, cc)
    saved = unit.read_text()
    unit.write_text("module sample; invalid syntax")
    emit("import std.console; void main() {}")
    emit("import std.sample; void main() {}", "sample")
    unit.write_text("module sample; import std.sample as again;")
    emit(program, "cannot import itself")
    unit.write_text("module sample; import std.extra0;")
    cycle = library / "extra0/src/extra0/api.meo"
    original_leaf = cycle.read_bytes()
    cycle.write_text("module extra0; import std.sample;")
    emit("import std.sample; void main() {}", "circular import")
    cycle.write_bytes(original_leaf)
    unit.write_text(saved)
    manifest = unit.parents[2] / "meo.toml"
    valid = manifest.read_text()
    manifest.write_text(valid.replace(revision, "stdlib_revision = 1"))
    emit(program, "incompatible standard library revision")
    manifest.write_text(valid.replace('name="sample"', 'name="other"'))
    emit(program, "expected standard package")
    outside = root / "outside"
    outside.mkdir()
    manifest.write_text(valid.replace("../inner", "../../outside"))
    emit(program, "standard package escapes the installed standard library")
    manifest.write_text(valid)
    conflict = library / "inner/src/sample"
    conflict.mkdir()
    collision = conflict / "api.meo"
    collision.write_text("module sample;")
    emit(program, "visible from both")
    collision.unlink()
    unit.rename(unit.with_suffix(".hidden"))
    emit(program, "could not resolve standard module")
    unit.with_suffix(".hidden").rename(unit)
    for bad in [added + 'sample="all"\n', added + '"../inner"="all"\n',
                added + 'Sample="all"\n', added.replace(revision, "stdlib_revision=1"),
                added.replace('process = "process"', 'process = "all"')]:
        catalog.write_text(bad)
        emit(program, "invalid standard provider catalog")
    catalog.unlink()
    emit("import builtin.console; void main() {}", "invalid standard provider catalog")
    emit("void main() {}")
    catalog.write_text(added)
    assert emit(program) == standard
    catalog.write_text(original)
    emit(program, "unknown standard module")
    emit(program.replace("std.", "builtin."), "unknown standard module")
    emit("import sample; void main() { sample.answer(); }")
    print("PASS dynamic provider addition, eight imports, private dependency, aliases, local namesake, "
          "containment, cycles, visibility, lazy reads, "
          "invalid catalog, missing entry, revision, removal and output preservation")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(args.compiler.resolve(), args.cc.resolve(), Path(directory))
