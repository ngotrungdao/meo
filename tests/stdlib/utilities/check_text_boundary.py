"""Audit handwritten text dependencies and exercise renamed package providers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
from collections import Counter
import re
import shutil
import subprocess
import sys
import tempfile

from tests.interop.bindings.check_scalar_bindings import FIXTURES, emit

ROOT = FIXTURES.parent
import embed_basic
from compiler_sources import sources


# The same words name enum fields, native storage and collection operations.
# Limit these exceptions by file and occurrence count.
SHARED = {
    "frontend/parser_declarations.c": Counter(count=2),
    "sema/sema_expressions.c": Counter(count=5, contains=1, replace=1, indexOf=1, lastIndexOf=1),
    "lowering/emit_c_fields.c": Counter(count=1),
    "lowering/emit_c_methods.c": Counter(count=1),
    "lowering/emit_c_builtin_receiver.c": Counter(count=1),
}
FORBIDDEN = re.compile(
    r"meo_text_\w*|MeoTextSpan|compiler_text_source|text_uses|USE_TEXT\b|"
    r"compiler_default_string_binding|resolve_string_call|"
    r"emit_c_text_helper|(?:string|text|method)_redirect\w*|std\.text\b|text_provider|text_adapter|pilot string binding|"
    r"meo_string_(?:join|trim|repeat|parse|append_(?:bool|int|uint|float))\w*",
    re.IGNORECASE,
)


def violations(root, methods):
    for folder in ("compiler", "scripts"):
        for path in (root / folder).rglob("*"):
            if path.suffix.lower() not in (".c", ".h", ".py", ".inc", ".cpp", ".ps1", ".sh"):
                continue
            if path == root / "compiler/src/embedded_basic.h":
                continue
            body = path.read_text(encoding="utf-8")
            for hit in FORBIDDEN.finditer(re.sub(r'"\s*"', '', body)):
                yield path, hit.group()
            literals = Counter(token for token in re.findall(r"""["'](\w+)["']""", body)
                               if token in methods)
            if root / "compiler/src" in path.parents:
                literals -= SHARED.get(path.relative_to(root / "compiler/src").as_posix(), Counter())
            for token in literals:
                yield path, token


def audit(root):
    bindings = embed_basic.tomllib.loads((ROOT / "stdlib/default-bindings.toml").read_text(encoding="utf-8"))
    methods = set(bindings["default"]["string"])
    errors = list(violations(ROOT, methods))
    assert not errors, errors
    injected = root / "compiler/src/injected.c"
    injected.parent.mkdir(parents=True)
    names = ["meo_text_append_" + suffix for suffix in ("char4", "uint", "int", "float", "bool")]
    names.extend(["meo_text_join", "string_redirect", "parseInt64"])
    injected.write_text("\n".join(f'call("{name}");' for name in names))
    assert {name for _, name in violations(root, methods)} == set(names)
    print("PASS handwritten text boundary and injected violations")
    assert embed_basic.HEADER.read_text(encoding="utf-8") == embed_basic.render(), "stale embedded_basic.h"
    print("PASS resolver-free snapshot freshness")


def grouped_units(tool, root, library):
    folder = library / "text/src/text"
    src, out = root / "group.meo", root / "group.c"
    src.write_text('void main() { "a".count("a"); }')
    unrelated = folder / "format_float.meo"
    saved = unrelated.read_bytes()
    try:
        unrelated.unlink()
        emit(tool, src, out)
        code = out.read_bytes()
        assert b"meo_text_count(" in code
        assert b"meo_text_compare(" not in code and b"meo_text_contains(" not in code
        src.write_text('void main() { (1.25).toString(); }')
        emit(tool, src, out, False)
    finally:
        unrelated.write_bytes(saved)
    # Equal signatures must follow the label even after package reordering.
    # Use the reordered files for both the installed and regenerated hosts.
    for name in ("template", "format_integer"):
        path = folder / (name + ".meo")
        module, *entries = path.read_text(encoding="utf-8").strip().split("\n\n")
        assert len(entries) > 1
        path.write_text("\n\n".join([module, *reversed(entries)]) + "\n", encoding="utf-8")
    print("PASS lazy group loading, sibling omission and missing group rejection")


def rename(library):
    package = library / "text"
    manifest = embed_basic.tomllib.loads((package / "meo.toml").read_text(encoding="utf-8"))
    names = {symbol for group in manifest["native"]["select"].values() for symbol in group
             if symbol.startswith(("meo_text_append_", "meo_text_template_")) or symbol == "meo_text_join"}
    assert len(names) == 18, "review the private scalar, template and join helper set"
    names.add("meo_text_append_float")
    mapping = {name: "trial_" + name[8:] for name in names}
    pattern = re.compile(r"\b(" + "|".join(sorted(names)) + r")\b")
    for path in [package / "meo.toml", *package.rglob("*.meo"), *package.rglob("*.h")]:
        body = path.read_text(encoding="utf-8")
        if pattern.search(body):
            path.write_text(pattern.sub(lambda m: mapping[m.group()], body), encoding="utf-8")
    return mapping


def embedded_driver(root, cc):
    # Only compiler_modules.c includes the snapshot. Compile its disposable
    # copy beside the regenerated header, using the normal compiler sources.
    old = embed_basic.ROOT
    try:
        embed_basic.ROOT = root
        snapshot = embed_basic.render()
    finally:
        embed_basic.ROOT = old
    (root / "embedded_basic.h").write_text(snapshot, encoding="utf-8")
    units = [p for group in ("core", "sema", "frontend", "codegen") for p in sources(group)]
    module = ROOT / "compiler/src/core/compiler_modules.c"
    units[units.index(module)] = shutil.copy2(module, root)
    driver = root / "driver.c"
    driver.write_text("""#include "compiler.h"
int main(void) {
    char source[16384];
    size_t n = fread(source, 1, sizeof source, stdin);
    if (n == sizeof source || ferror(stdin)) return 2;
    source[n] = 0;
    return !meo_generate("probe.meo", source, stdout, 1);
}
""")
    includes = [arg for name in ("compiler/include", "compiler/src", "compiler/src/core", "driver",
                                 "runtime", "third_party/tomlc17") for arg in ("-I", ROOT / name)]
    exe = root / "embedded.exe"
    libs = ["-liconv"] if sys.platform == "darwin" else []
    subprocess.run([cc, "-std=c99", *includes, driver, ROOT / "compiler/src/core/compiler.c",
                    *units, "-lm", *libs, "-o", exe], check=True)
    return exe


def exercise(tool, cc, root, library, names):
    driver = embedded_driver(root, cc)
    src, out, exe = root / "probe.meo", root / "program.c", root / "program.exe"
    scalar = (FIXTURES / "language/expressions/runtime/phase96_scalar.meo").read_text(encoding="utf-8")
    live = scalar.rsplit("}", 1)[0] + """
    own List<string> parts = new List<string>();
    parts.add("a"); parts.add("b");
    check(parts.join("-") == "a-b");
    check(`${null}${dValue.toString()}` == "null" + dValue.toString());
}"""
    dead = """void unused() { string xValue = `${true}`; own List<string> l = new List<string>();
    l.join("-"); } void main() { "a".count("b"); }"""
    for program, required in [(live, True), (dead, False)]:
        src.write_text(program, encoding="utf-8")
        for embedded in (False, True):
            if embedded:
                out.write_bytes(subprocess.check_output([driver], input=program.encode()))
            else:
                emit(tool, src, out)
            code = subprocess.check_output([cc, "-std=c99", "-E", "-I", library, out])
            tokens = set(re.findall(rb"\b\w+\b", code))
            for old, new in names.items():
                assert old.encode() not in tokens, old
                assert (new.encode() in tokens) == required, (embedded, required, new)
            subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", library, out,
                            "-lm", "-o", exe], check=True)
            subprocess.run([exe], check=True, timeout=15)
    print("PASS 19 renamed helpers and dead groups in installed and resolver-free programs")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        audit(root)
        tool = Path(shutil.copy2(args.compiler.resolve(), root))
        library = root / "stdlib"
        shutil.copytree(args.compiler.resolve().parent / "stdlib", library)
        grouped_units(tool, root, library)
        exercise(tool, args.cc.resolve(), root, library, rename(library))


if __name__ == "__main__":
    main()
