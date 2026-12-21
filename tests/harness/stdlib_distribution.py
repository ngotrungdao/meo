"""Check standard distribution and isolation from ordinary dependencies."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from build import publish_compiler, stage_stdlib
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
    assert {p.name for p in (staged / "console/native/windows-x86_64").iterdir()} == {"api.h", "code.a"}


def check_packages(root, compiler):
    # Exercise the current package loader with explicit test dependencies.
    # The ordinary import namespace remains separate from future std lookup.
    names = ("console", "filesystem", "native", "net", "process")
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
    # A copied package cannot acquire private runtime bindings by name.
    for name, body in (("console", "public int64 readLine() { return 40; }"),
                       ("process", "public int64 argumentCount() { return 2; }")):
        local = root / name
        (local / "src" / name).mkdir(parents=True)
        (local / "vo4.toml").write_bytes((packages / name / "vo4.toml").read_bytes())
        (local / "src" / name / "main.vo4").write_text(f"module {name}; {body}")
        manifest = manifest.replace(f"../stdlib/{name}", f"../{name}")
    for name in ("console", "process"):
        (root / "app/vo4.toml").write_text(manifest.replace(f"../{name}", f"../stdlib/{name}"))
        result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
        assert result.returncode == 1 and "api.vo4" in result.stderr and "expected '{'" in result.stderr, result.stderr
    (root / "app/vo4.toml").write_text(manifest)
    (source / "main.vo4").write_text(program + "import std.console { print }; void main() { print(console.readLine() + process.argumentCount()); }")
    result = subprocess.run([compiler, "build"], cwd=root / "app", capture_output=True, text=True)
    if result.returncode:
        raise RuntimeError(result.stderr)
    exe = Path(result.stdout.strip())
    assert subprocess.check_output([exe], cwd=root, text=True).strip() == "42"
    assert snapshot(packages) == before


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    assert HEADER.read_text(encoding="utf-8") == render(), "Run python scripts/embed_basic.py"
    with tempfile.TemporaryDirectory(prefix="vo4 distribution ") as tmp:
        root = Path(tmp)
        check_publish(root)
        assert snapshot(root / "stdlib") == snapshot(compiler.parent / "stdlib")
        check_packages(root, compiler)
    print("PASS standard library distribution, package loading and rollback")


if __name__ == "__main__":
    main()
