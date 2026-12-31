"""Build the host's offline GUI starter from the existing pinned recipes."""
import argparse
import json
import os
from pathlib import Path
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

import kit
import prepare

ROOT = Path(__file__).resolve().parent


def pack(compiler, vendor, output):
    output.mkdir(parents=True, exist_ok=True)
    name = f"meo-gui-{kit.VERSION}-{kit.host()}.pyz"
    target = output / name
    kit.fresh(target)
    files = {"__main__.py": ROOT / "kit.py", "LICENSE": ROOT.parents[1] / "LICENSE",
             "main.meo": ROOT / "starter/main.meo", "README.md": ROOT / "starter/README.txt"}
    for source in sorted(vendor.rglob("*")):
        if source.is_file():
            files["vendor/" + source.relative_to(vendor).as_posix()] = source
    manifest = {"version": kit.VERSION, "host": kit.host(), "compiler": kit.compiler_version(compiler),
                "nuklear": "4.13.4", "sdl": "3.4.22", "files": {}}
    with tempfile.TemporaryDirectory(dir=output) as tmp:
        archive = Path(tmp) / name
        with ZipFile(archive, "w", ZIP_DEFLATED) as out:
            for entry, source in files.items():
                data = source.read_bytes()
                manifest["files"][entry] = kit.digest(data)
                out.writestr(entry, data)
            out.writestr("kit.json", json.dumps(manifest, sort_keys=True, indent=2) + "\n")
        with ZipFile(archive) as check:
            kit.validate(check, compiler)
        os.link(archive, target)
    print(f"Created {target}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--header", required=True, type=Path)
    parser.add_argument("--cache", required=True, type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as scratch:
        vendor = Path(scratch) / "vendor"
        prepare.stage(compiler, args.header.resolve(), args.cache.resolve(), vendor)
        pack(compiler, vendor, args.output)
