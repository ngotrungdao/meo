"""Check generator parity, stale outputs and rejected input in a disposable CLI."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unicodedata

ROOT = Path(__file__).resolve().parents[3]
if not __package__:
    sys.path.append(str(ROOT))

from tests.interop.author.sample_data import recipes


def run(cwd, *command, error=None):
    result = subprocess.run(command, cwd=cwd, capture_output=True, text=True,
                            encoding="utf8", errors="replace", timeout=180)
    if result.returncode != (1 if error else 0) or (error and error not in result.stderr):
        raise AssertionError(f"{command} in {cwd}: {result.returncode}\n{result.stdout}\n{result.stderr}")
    return result.stdout


def check_inputs():
    if any(path for name in ("bind", "bindgen")
           for path in (ROOT / "tools" / name).rglob("*.py")):
        raise AssertionError("Binding-tool Python development checks belong under tests or scripts")
    run(ROOT, sys.executable, "-B", ROOT / "scripts/check_bind_rules.py", "--check")
    data = ROOT / "tools/bindgen/recipes.json"
    if json.loads(data.read_bytes()) != json.loads(json.dumps(recipes())):
        raise AssertionError(f"{data} differs from the reviewed provider fixtures")
    if unicodedata.unidata_version == "17.0.0":
        packed = "".join(f"{code:07d}" + "".join(f"{ord(x):07d}" for x in folded.ljust(3, "\0"))
                         for code in range(0x110000)
                         if (folded := chr(code).casefold()) != chr(code))
        generated = (ROOT / "tools/bind/src/bindtool/data.meo").read_text(encoding="utf8")
        if 'return "' + packed + '";' not in generated:
            raise AssertionError("Unicode 17 case folding differs from the embedded table")


def exercise(compiler, root):
    tools = root / "tools"
    tools.mkdir()
    run(tools, compiler, "create", "cli", "bindgen")
    app = tools / "bindgen"
    project = ROOT / "tools/bindgen"
    shutil.copytree(project / "src", app / "src", dirs_exist_ok=True)
    shutil.copyfile(project / "recipes.json", app / "recipes.json")
    unicode_data = Path("stdlib/text/native/unicode/unicode_case_data.h")
    for path in [unicode_data, *[p.relative_to(ROOT) for p in (ROOT / "scripts").glob("native*.in")]]:
        (root / path.parent).mkdir(parents=True, exist_ok=True)
        shutil.copyfile(ROOT / path, root / path)
    output = tools / "bind/src/bindtool"
    output.mkdir(parents=True)
    expected = {name: (ROOT / "tools/bind/src/bindtool" / name).read_bytes()
                for name in ("data.meo", "template.meo")}
    run(app, compiler, "build")
    if "PASS bindgen --write" not in run(app, compiler, "run", "--", "--write"):
        raise AssertionError("generator did not publish the requested outputs")
    exe = app / "build" / ("bindgen" + compiler.suffix)
    run(app, exe, "--check")
    if {p.name: p.read_bytes() for p in output.iterdir()} != expected:
        raise AssertionError("generated sources differ from the checkout")
    stale = output / "data.meo"
    stale.write_bytes(b"stale")
    run(app, exe, "--check", error="stale")
    if stale.read_bytes() != b"stale":
        raise AssertionError("check mode wrote to the source tree")
    run(app, exe, "--write")
    events = root / "scripts/native_events.c.in"
    original = events.read_bytes()
    events.write_bytes(original + b"/* @fragment CONTROL */\n")
    run(app, exe, "--write", error="duplicate fragment")
    events.write_bytes(original)
    header = root / unicode_data
    source = header.read_bytes()
    prefix, marker, folds = source.partition(b"MeoCaseMapping meo_case_fold[]")
    if not marker or b"0xB5, 0xB5" not in folds:
        raise AssertionError("missing fold mutation target")
    header.write_bytes(prefix + marker + folds.replace(b"0xB5, 0xB5", b"0x41, 0xB5", 1))
    run(app, exe, "--write", error="overlapping range")
    header.write_bytes(source)
    (app / "recipes.json").write_bytes(b"{")
    run(app, exe, "--write", error="recipes.json")
    run(app, exe, "--unknown", error="usage:")
    if {p.name: p.read_bytes() for p in output.iterdir()} != expected:
        raise AssertionError("rejected input changed the published sources")
    shutil.copyfile(project / "recipes.json", app / "recipes.json")
    run(app, exe, "--check")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    check_inputs()
    with tempfile.TemporaryDirectory(prefix="bind generator ") as folder:
        exercise(args.compiler.resolve(strict=True), Path(folder))
    print("PASS bindgen parity, check mode, rejected inputs and retry")
