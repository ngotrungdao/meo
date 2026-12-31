"""Publish the two offline dependencies and their Meo integration as siblings."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent


def stage(compiler, header, cache, destination):
    if destination.exists() or destination.is_symlink():
        raise FileExistsError("choose a fresh vendor directory")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        vendor = Path(tmp) / "vendor"
        subprocess.run([sys.executable, "-B", ROOT.parent / "nuklear/prepare.py",
                        "--compiler", compiler, header, vendor / "nuklear"], check=True)
        subprocess.run([sys.executable, "-B", ROOT.parent / "sdl/prepare.py",
                        cache, vendor / "sdl"], check=True)
        pkg = vendor / "nuklear_sdl"
        shutil.copytree(ROOT / "src", pkg / "src")
        shutil.copyfile(ROOT / "meo.toml", pkg / "meo.toml")
        vendor.rename(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    stage(args.compiler, args.header, args.cache, args.destination)
