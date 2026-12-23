"""Run the Phase 9.3 counted-borrow and same-name lookup fixtures."""

from pathlib import Path
import argparse
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    fixtures = Path(__file__).resolve().parents[1] / "fixtures"
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for name in ("phase9_contains_package", "phase9_contains_counted"):
            c, executable = root / f"{name}.c", root / f"{name}.exe"
            subprocess.run([args.compiler.resolve(), "--emit-c", fixtures / f"{name}.vo4", c],
                           check=True, capture_output=True, text=True)
            subprocess.run([args.cc.resolve(), "-std=c99", c, "-lm", "-o", executable],
                           check=True, capture_output=True, text=True)
            subprocess.run([executable], check=True, capture_output=True, text=True)
    print("PASS counted UTF-8, evaluation order, qualified and same-named user calls")


if __name__ == "__main__":
    main()
