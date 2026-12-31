"""Prepare the optional AI CLI experiment's SQLite/Genann inputs offline."""
import argparse
from pathlib import Path
import shutil
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from meow.packages.prepare_data import checked, stage as stage_sqlite

GENANN = "3e233ec5ec7cfdaa521ce274ae153d7761fce8a11b2995509c10a2ad410faf5e"
COMMIT = "8dcd1db031c53176cffcbe4a7530ce040bb59b1d"


def stage(compiler, sqlite, genann, dest):
    if dest.exists() or dest.is_symlink():
        raise FileExistsError(dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as temporary:
        packages = Path(temporary) / "vendor"
        stage_sqlite(compiler, sqlite, packages)
        target = packages / "genann"
        shutil.copytree(Path(__file__).resolve().parent / "packages/genann", target)
        with tarfile.open(fileobj=checked(genann, GENANN), mode="r:gz") as archive:
            for name in ("genann.h", "genann.c", "LICENSE"):
                with archive.extractfile(f"genann-{COMMIT}/{name}") as source:
                    (target / "native" / name).write_bytes(source.read())
        packages.rename(dest.resolve())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("compiler", "sqlite", "genann"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    stage(args.compiler, args.sqlite, args.genann, args.destination)
