#!/usr/bin/env python3
"""Build and run the stock library example without modifying its source tree."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import sys
import shutil
import subprocess
import tempfile


ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for the external consumer")
    parser.add_argument("--clang", type=Path, help="Clang backend used by non-Windows compiler drivers")
    args = parser.parse_args()
    compiler, backend = args.compiler.resolve(), args.cc.resolve()
    environment = dict(os.environ)
    if os.name != "nt":
        if not args.clang:
            parser.error("--clang is required on non-Windows hosts")
        environment["MEO_CLANG"] = str(args.clang.resolve())
    with tempfile.TemporaryDirectory(prefix="meo-stock-example-") as directory:
        root = Path(directory)
        package = root / "stock"
        shutil.copytree(ROOT / "examples" / "95_stock_library", package)

        def run(command):
            result = subprocess.run([str(value) for value in command], cwd=package, env=environment,
                                    capture_output=True, text=True, timeout=120)
            if result.returncode:
                raise RuntimeError(f"{command}: {result.returncode}\n{result.stdout}{result.stderr}")
            return result.stdout.strip()

        bundle = Path(run([compiler, "build"]))
        library = bundle / ("stock.dll" if os.name == "nt" else "libstock.dylib" if sys.platform == "darwin" else "libstock.so")
        executable = root / ("consumer.exe" if os.name == "nt" else "consumer")
        run([backend, "-std=c99", "-I", bundle, package / "consumer.c", library, "-o", executable])
        if os.name == "nt":
            shutil.copyfile(library, root / library.name)
        else:
            key = "DYLD_LIBRARY_PATH" if sys.platform == "darwin" else "LD_LIBRARY_PATH"
            environment[key] = os.pathsep.join(
                filter(None, (str(bundle), environment.get(key))))
        if run([executable]) != "widget: 5":
            raise RuntimeError("Stock consumer produced unexpected output")
        print("PASS stock library example")


if __name__ == "__main__":
    main()
