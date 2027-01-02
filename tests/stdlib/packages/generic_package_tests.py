#!/usr/bin/env python3
"""Exercise generic methods, interfaces, and inheritance across packages."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import tempfile

from tests.support.test_support import run_command


FIXTURES = TESTS
CASES = (
    ("method", "module\n7\nitem:8\ngeneric\n9\nstruct"),
    ("interface", "package:7\nmodule\ncross:2\ntrue"),
    ("inheritance", "custom:tea:1\ndecorated:coffee\nlabel:sugar"),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="generic-catalog-") as directory:
        example = FIXTURES.parent / "examples" / "97_generic_catalog"
        root = Path(directory) / "example"
        shutil.copytree(example, root, ignore=shutil.ignore_patterns("build", "meo.lock"))
        app = root / "app"
        status, text = run_command([compiler, "build"], app)
        if status:
            raise RuntimeError(f"Catalog dependency build failed: {text}")
        executable = app / "build" / ("app.exe" if os.name == "nt" else "app")
        status, text = run_command([executable], app)
        if status or text != "Dune\n3\nDune\ntrue":
            raise RuntimeError(f"Catalog execution failed: {text}")
        source = app / "src" / "app" / "main.meo"
        source.write_text("module app; import catalog; void main() { "
                          "catalog.Entry<float64, string> badValue; }\n")
        status, text = run_command([compiler, "build"], app)
        if status != 1 or "must be a hashable type" not in text:
            raise RuntimeError(f"Catalog dependency accepted an invalid key or failed unexpectedly: {text}")
        print("PASS generic catalog dependency and imported key constraint")
    for kind, expected in CASES:
        with tempfile.TemporaryDirectory(prefix=f"generic-{kind}-package-") as directory:
            root = Path(directory)
            source = root / "src"
            source.mkdir()
            package = f"generic_{kind}_app"
            for name in (package, f"generic_{kind}_lib"):
                shutil.copytree(FIXTURES / "language/modules/projects" / name, source / name)
            (root / "meo.toml").write_text(
                f"[package]\nname = '{package}'\nkind = 'application'\n", encoding="utf-8"
            )
            status, text = run_command([compiler, "build"], root)
            if status:
                raise RuntimeError(f"Generic {kind} package build failed: {text}")
            executable = root / "build" / (package + (".exe" if os.name == "nt" else ""))
            status, text = run_command([executable], root)
            if status or text != expected:
                raise RuntimeError(f"Generic {kind} package execution failed: {text}")
            print(f"PASS generic {kind} package")


if __name__ == "__main__":
    main()
