"""Stage external SQLite and Genann packages from verified offline archives."""
import argparse
import hashlib
import io
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parent
SQLITE = "c3408626159420e3096ff78825648787eb92e3e1250ecbae1ea096cfeb1fd782"
GENANN = "3e233ec5ec7cfdaa521ce274ae153d7761fce8a11b2995509c10a2ad410faf5e"
COMMIT = "8dcd1db031c53176cffcbe4a7530ce040bb59b1d"


def checked(path, pin):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != pin:
        raise ValueError(f"{path}: source pin mismatch")
    return io.BytesIO(data)


def stage(compiler, sqlite, genann, dest):
    if dest.exists() or dest.is_symlink():
        raise FileExistsError(dest)
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        scratch = Path(tmp).resolve()
        packages = scratch / "vendor"
        for name in ("sqlite", "genann"):
            shutil.copytree(ROOT / name, packages / name)
        sql = packages / "sqlite"
        with zipfile.ZipFile(checked(sqlite, SQLITE)) as archive:
            for name in ("sqlite3.h", "sqlite3.c"):
                target = sql / "native" / name if name.endswith(".h") else scratch / name
                target.write_bytes(archive.read("sqlite-amalgamation-3550000/" + name))
        with tarfile.open(fileobj=checked(genann, GENANN), mode="r:gz") as archive:
            for name in ("genann.h", "genann.c", "LICENSE"):
                with archive.extractfile(f"genann-{COMMIT}/{name}") as f:
                    (packages / "genann/native" / name).write_bytes(f.read())
        cc, ar = ["/usr/bin/clang", "-fPIC"], "/usr/bin/ar"
        if os.name == "nt":
            base = compiler.resolve().parent
            cc = [base / "llvm/bin/clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
                  f"--sysroot={base / 'mingw'}"]
            ar = base / "llvm/bin/llvm-ar.exe"
        (sql / "sdk").mkdir()
        subprocess.run([*cc, "-O1", "-DSQLITE_OMIT_LOAD_EXTENSION", "-DSQLITE_DQS=0",
                        "-DSQLITE_DEFAULT_FOREIGN_KEYS=1", "-c", "sqlite3.c", "-o", "sqlite3.o"],
                       cwd=scratch, check=True)
        subprocess.run([*cc, "-O1", "-c", sql / "native/db.c", "-o", "db.o"], cwd=scratch, check=True)
        subprocess.run([ar, "rcs", sql / "sdk/sqlite.a", "db.o", "sqlite3.o"], cwd=scratch, check=True)
        if sys.platform == "darwin":
            # As with typography, keep the engine behind the reviewed C exports.
            # The raw allocation probe links the static archive with its own db.c.
            lib = sql / "sdk/libmeosqlite.dylib"
            subprocess.run([*cc, "-dynamiclib", "db.o", "sqlite3.o",
                            "-Wl,-exported_symbol,_db_*", "-install_name",
                            "@loader_path/" + lib.name, "-o", lib], cwd=scratch, check=True)
            manifest = sql / "meo.toml"
            manifest.write_text(manifest.read_text(encoding="utf8").replace(
                "sdk/sqlite.a", "sdk/" + lib.name), encoding="utf8")
        packages.rename(dest.resolve())


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for option in ("compiler", "sqlite", "genann"):
        p.add_argument("--" + option, type=Path, required=True)
    p.add_argument("destination", type=Path)
    a = p.parse_args()
    stage(a.compiler, a.sqlite, a.genann, a.destination)
