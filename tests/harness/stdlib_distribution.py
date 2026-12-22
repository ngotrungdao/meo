"""Check standard distribution and isolation from ordinary dependencies."""
import argparse
import re
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from build import publish_compiler, stage_stdlib
from compiler_sources import sources
from embed_basic import HEADER, render


def snapshot(directory):
    return {p.relative_to(directory): p.read_bytes() for p in directory.rglob("*") if p.is_file()}


def check_publish(root):
    output = root / "vo4c.exe"
    installed = root / "stdlib"
    installed.mkdir()
    marker = installed / "user.txt"
    marker.write_text("keep")
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        built = Path(tmp) / output.name
        built.write_bytes(b"first")
        try:
            publish_compiler(built, output)
        except RuntimeError:
            assert marker.read_text() == "keep" and not output.exists()
        else:
            raise AssertionError("unmanaged library replaced")
    installed.rename(root / "unmanaged")

    for data in (b"first", b"second"):
        with tempfile.TemporaryDirectory(dir=root) as tmp:
            built = Path(tmp) / output.name
            built.write_bytes(data)
            publish_compiler(built, output)
        assert output.read_bytes() == data

    before = snapshot(installed)
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        built = Path(tmp) / output.name
        built.write_bytes(b"third")
        with patch("build.os.replace", side_effect=PermissionError("locked compiler")):
            try:
                publish_compiler(built, output)
            except PermissionError:
                pass
            else:
                raise AssertionError("expected publication failure")
        assert output.read_bytes() == b"second" and snapshot(installed) == before

    broken = root / "broken" / "console"
    broken.mkdir(parents=True)
    (broken / "vo4.toml").write_text('[package]\nname = "console"\nkind = "library"\n')
    try:
        stage_stdlib(broken.parent, root / "incomplete")
    except RuntimeError:
        pass
    else:
        raise AssertionError("missing source module accepted")


    (broken / "src/console").mkdir(parents=True)
    (broken / "src/console/main.vo4").write_text("module console;")
    folder = broken / "native/windows-x86_64"
    folder.mkdir(parents=True)
    for name in ("api.h", "code.a", "code.obj", "code.c"):
        (folder / name).write_bytes(b"fixture")
    staged = root / "adapter"
    stage_stdlib(broken.parent, staged)
    assert {p.name for p in (staged / "console/native/windows-x86_64").iterdir()} == {"api.h", "code.a", "code.c"}


def check_packages(root, compiler):
    # Exercise the current package loader with explicit test dependencies.
    # The ordinary import namespace remains separate from future std lookup.
    names = ("console", "filesystem", "native", "net", "process", "text")
    source = root / "app" / "src" / "app"
    source.mkdir(parents=True)
    packages = root / "stdlib"
    manifest = '[package]\nname = "app"\nkind = "application"\n[dependencies]\n'
    program = "module app;\n"
    for name in names:
        manifest += f'{name} = {{ path = "../stdlib/{name}" }}\n'
        program += f"import {name};\n"
    (root / "app" / "vo4.toml").write_text(manifest)
    (source / "main.vo4").write_text(program + 'import std.console { print }; void main() { print(42); }\n')
    before = snapshot(packages)
    # Local modules can reuse package names without acquiring compiler bindings.
    for name, body in (("console", "public int64 readLine() { return 40; }"),
                       ("filesystem", "public int64 info() { return 0; }"),
                       ("process", "public int64 argumentCount() { return 2; }")):
        local = root / name
        (local / "src" / name).mkdir(parents=True)
        (local / "vo4.toml").write_bytes((packages / name / "vo4.toml").read_bytes().split(b"[native]")[0])
        (local / "src" / name / "main.vo4").write_text(f"module {name}; {body}")
        manifest = manifest.replace(f"../stdlib/{name}", f"../{name}")
    (root / "app/vo4.toml").write_text(manifest.replace("../process", "../stdlib/process"))
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    assert subprocess.check_output([Path(result.stdout.strip())], text=True).strip() == "42"
    # Even the former private primitive spelling needs a real body.
    local_api = root / "process/src/process/main.vo4"
    saved = local_api.read_bytes()
    local_api.write_bytes(saved + b" int64 _argumentCount();")
    (root / "app/vo4.toml").write_text(manifest)
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    assert result.returncode == 1 and "expected '{'" in result.stderr, result.stderr
    local_api.write_bytes(saved)
    (root / "app/vo4.toml").write_text(manifest)
    (source / "main.vo4").write_text(program + "import std.console { print }; void main() { print(console.readLine() + process.argumentCount()); }")
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)
    exe = Path(result.stdout.strip())
    assert subprocess.check_output([exe], cwd=root, text=True).strip() == "42"
    assert snapshot(packages) == before


def check_standalone(root, compiler):
    app = root / "standalone" / "app"
    app.mkdir(parents=True)
    source = app / "main.vo4"
    output = app.parent / "program.c"
    # Unused imports contribute no native source. Both spellings of a live
    # provider must still emit a single adapter, including async reads.
    for imports, body in (
        ("", ""),
        ("import std.console;", ""),
        ("import std.console;", 'console.write("ok");'),
        ("import builtin.console as old; import std.console as io;",
         'io.writeAsync(old.readLineAsync() ?? "EOF");'),
    ):
        expected = b"vo4ConsoleArm(" if "Async" in body else b"vo4ConsoleWrite("
        source.write_text(f"module app; {imports} void main() {{ {body} }}")
        subprocess.run([compiler, "--emit-c", source, output], cwd=root, check=True)
        code = output.read_bytes()
        for symbol in (b"vo4ConsoleRead(", b"vo4ConsoleWrite(", b"vo4ConsoleArm("):
            definition = b"static int64_t " + symbol
            assert code.count(definition) == int(bool(body) and symbol == expected), (imports, definition)


def check_legacy_host(root, cc):
    # A resolver-free C host can still load legacy packages whose own
    # imports use std.*. Both files of the native provider are needed.
    host = root / "host.c"
    host.write_text(r"""
#include "compiler.h"
int main(void) {
    return !vo4_generate("legacy.vo4",
        "module legacy; import builtin.console as io; import builtin.native as n; "
        "void main() { n.Utf8Decoder s_d = new n.Utf8Decoder(); "
        "NativeBuffer s_b = new NativeBuffer(1); s_b[0] = 65; "
        "io.write(s_d.decode(s_b, 0, 1)); s_d.finish(); }", stdout, 1);
}
""")
    includes = [arg for name in ("include", "src", "runtime") for arg in ("-I", ROOT / "compiler" / name)]
    units = [path for group in ("core", "frontend", "sema", "codegen") for path in sources(group)]
    generator = root / "host.exe"
    subprocess.run([cc, "-std=c99", *includes, host, ROOT / "compiler/src/compiler.c",
                    *units, "-o", generator], check=True)
    output = root / "legacy.c"
    with output.open("wb") as stream:
        subprocess.run([generator], stdout=stream, check=True)
    program = root / "legacy.exe"
    subprocess.run([cc, "-std=c99", "-I", root / "stdlib", output, "-o", program], check=True)
    assert subprocess.check_output([program]) == b"A"
    print("PASS source-only legacy imports with standard provider dependencies")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, help="Also check resolver-free C hosts")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    for source in (ROOT / "stdlib").rglob("*.vo4"):
        if re.search(r"\bimport\s+builtin\s*\.", source.read_text(encoding="utf-8")):
            raise AssertionError(f"Use std.* imports in {source}")
    assert HEADER.read_text(encoding="utf-8") == render(), "Run python scripts/embed_basic.py"
    with tempfile.TemporaryDirectory(prefix="vo4 distribution ") as tmp:
        root = Path(tmp).resolve()
        check_publish(root)
        assert snapshot(root / "stdlib") == snapshot(compiler.parent / "stdlib")
        if args.cc:
            check_legacy_host(root, args.cc.resolve())
        check_standalone(root, compiler)
        check_packages(root, compiler)
    print("PASS standard library distribution, package loading and rollback")


if __name__ == "__main__":
    main()
