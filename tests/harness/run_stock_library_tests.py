#!/usr/bin/env python3
"""Build and run the stock library example without modifying its source tree."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, backend = args.compiler.resolve(), args.tcc.resolve()
    environment = dict(os.environ)
    if os.name != "nt":
        environment["VO4_TCC"] = str(backend)
    with tempfile.TemporaryDirectory(prefix="vo4-stock-example-") as directory:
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
        library = bundle / ("stock.dll" if os.name == "nt" else "libstock.so")
        executable = root / ("consumer.exe" if os.name == "nt" else "consumer")
        run([backend, "-std=c99", "-I", bundle, package / "consumer.c", library, "-o", executable])
        if os.name == "nt":
            shutil.copyfile(library, root / library.name)
        else:
            environment["LD_LIBRARY_PATH"] = os.pathsep.join(
                filter(None, (str(bundle), environment.get("LD_LIBRARY_PATH"))))
        if run([executable]) != "widget: 5":
            raise RuntimeError("Stock consumer produced unexpected output")
        print("PASS stock library example")


if __name__ == "__main__":
    main()
