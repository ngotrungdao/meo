#!/usr/bin/env python3
"""Exercise generic methods, interfaces, and inheritance across packages."""

import argparse
import os
from pathlib import Path
import shutil
import tempfile

from test_support import run_command


FIXTURES = Path(__file__).resolve().parent
CASES = (
    ("method", "module\n7\nitem:8\ngeneric\n9\nstruct"),
    ("interface", "package:7\nmodule\ncross:2\ntrue"),
    ("inheritance", "custom:tea:1\ndecorated:coffee\nlabel:sugar"),
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    for kind, expected in CASES:
        with tempfile.TemporaryDirectory(prefix=f"generic-{kind}-package-") as directory:
            root = Path(directory)
            source = root / "src"
            source.mkdir()
            package = f"generic_{kind}_app"
            for name in (package, f"generic_{kind}_lib"):
                shutil.copytree(FIXTURES / "modules" / name, source / name)
            (root / "vo4.toml").write_text(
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
