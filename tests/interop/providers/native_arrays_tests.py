"""Exercise nested fixed-array adapters against the installed target compiler."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import subprocess
import tempfile

from tests.interop.projects.native_project_tests import published, put


FIXTURES = TESTS / "interop/bindings/arrays145"
MANIFEST = """
[native]
source = "bridge.h"
headers = ["api.h"]
units = ["adapter.c"]
"""


def exercise(compiler, work):
    env = dict(os.environ)
    env.pop("MEO_CLANG", None)
    app = work / "imageapp"

    def command(*args, cwd=app, reject=()):
        result = subprocess.run([compiler, *args], cwd=cwd, env=env, timeout=120,
                                capture_output=True, text=True, encoding="utf8")
        if result.returncode != int(bool(reject)) or any(s not in result.stderr for s in reject):
            raise RuntimeError((args, reject, result))
        if args == ("run",) and result.stdout.splitlines() != ["true", "true", "-2"]:
            raise RuntimeError(result)

    command("create", "cli", "imageapp", cwd=work)
    manifest = app / "meo.toml"
    put(manifest, manifest.read_text(encoding="utf8") + MANIFEST)
    put(app / "bridge.h", "/* Implemented by the independent C unit. */\n")
    for name in ("api.h", "image.h", "adapter.c"):
        shutil.copyfile(FIXTURES / name, app / name)
    source = app / "src/imageapp/main.meo"
    original = (FIXTURES / "main.meo").read_text(encoding="utf8")
    put(source, original)
    command("build")
    command("run")
    command("build", "--debug")
    previous = published(app)
    if "imageapp" + compiler.suffix not in previous:
        raise RuntimeError(previous)

    # Exercise the real C declarations. Never launch a mismatched provider.
    header = (FIXTURES / "image.h").read_text(encoding="utf8")
    for old, new, diagnostic in (
        ("int samples[2]", "unsigned int samples[2]", "sample type or count"),
        ("rows[2]", "rows[3]", "row type or count"),
        ("samples[2];", "samples[2]; int extra;", "row stride"),
        ("struct Image {", "struct __attribute__((packed)) Image {", "alignment"),
        ("rows[2];", "rows[2]; int extra;", "size"),
        ("int serial;\n    struct ImageRow rows[2];", "struct ImageRow rows[2];\n    int serial;", "offset"),
    ):
        put(app / "image.h", header.replace(old, new))
        command("build", reject=("adapter.c:", f"image {diagnostic} changed"))
        if published(app) != previous:
            raise RuntimeError(f"{diagnostic} rejection replaced an earlier build")

    put(app / "image.h", header)
    # A C field mapping names one member. It cannot smuggle in an indexing expression.
    put(source, original.replace('as "left"', 'as "samples[0]"'))
    command("build", reject=("main.meo:", "C struct field mapping must be a portable C identifier"))
    if published(app) != previous:
        raise RuntimeError("invalid mapping changed published outputs")
    put(source, original)
    command("run")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo arrays ") as directory:
        exercise(args.compiler.resolve(strict=True), Path(directory).resolve())
    print("PASS nested fixed-array copies, by-value round trips, six header drifts and mapping rollback")
