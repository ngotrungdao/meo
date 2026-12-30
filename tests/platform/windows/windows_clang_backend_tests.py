#!/usr/bin/env python3
"""Exercise the Windows Clang executable backend."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import tempfile

from tests.support.test_support import run_command


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-clang-backend-") as directory:
        root = Path(directory)
        work = root / "source \u5934"
        temporary = root / "temp \u5934"
        work.mkdir()
        temporary.mkdir()
        source = work / "program.meo"
        executable = work / "program.exe"
        source.write_text("import std.console { print }; void main() { print(42); }\n", encoding="utf-8")
        hostile = root / "hostile"
        hostile.mkdir()
        (hostile / "stdint.h").write_text("#error hostile compiler include path\n", encoding="utf-8")
        env = dict(os.environ, TEMP=str(temporary), TMP=str(temporary),
                   CPATH=str(hostile), LIBRARY_PATH=str(hostile))
        status, text = run_command([compiler, source], work, env)
        if status:
            raise RuntimeError(f"Clang source build failed: {text}")
        status, text = run_command([executable], work)
        if status or text != "42":
            raise RuntimeError(f"Clang executable failed: {text}")
        previous = executable.read_bytes()
        missing_system_root = {key: value for key, value in env.items() if key.upper() != "SYSTEMROOT"}
        status, text = run_command([compiler, source], work, missing_system_root)
        if status == 0 or "could not prepare isolated Clang environment" not in text:
            raise RuntimeError(f"Clang failure was not reported: {text}")
        if executable.read_bytes() != previous:
            raise RuntimeError("Clang failure changed the previous executable")
        if list(temporary.glob("meo-*")) or list(work.glob("meo-*")):
            raise RuntimeError("Clang source build left private staging directories")

        package = root / "package \u5934"
        package_source = package / "src" / "app"
        package_source.mkdir(parents=True)
        (package / "meo.toml").write_text(
            "[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package_source / "main.meo").write_text(
            "module app; import std.console { print }; void main() { print(42); }\n", encoding="utf-8")
        package_executable = package / "build" / "app.exe"
        status, text = run_command([compiler, "build"], package, env)
        if status:
            raise RuntimeError(f"Clang package build failed: {text}")
        status, text = run_command([package_executable], package)
        if status or text != "42":
            raise RuntimeError(f"Clang package executable failed: {text}")
        previous = package_executable.read_bytes()
        status, text = run_command([compiler, "build"], package, missing_system_root)
        if status == 0 or "could not prepare isolated Clang environment" not in text:
            raise RuntimeError(f"Clang package failure was not reported: {text}")
        if package_executable.read_bytes() != previous:
            raise RuntimeError("Clang package failure changed the previous executable")
        if list(temporary.glob("meo-*")) or list((package / "build").glob("meo-*")):
            raise RuntimeError("Clang package build left private staging directories")
        print("PASS Windows Clang executable backend")


if __name__ == "__main__":
    main()
