"""Run chained trim, exception ordering and atomic/finally flow."""

import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        generated = Path(directory) / "flow.c"
        executable = Path(directory) / "flow-check"
        source = ROOT / "tests/fixtures/phase9_trim_flow.meo"
        result = subprocess.run([args.compiler.resolve(), "--emit-c", source, generated],
                                capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        subprocess.run([args.cc.resolve(), "-std=c99", generated, "-lm", "-o", executable],
                       capture_output=True, text=True, check=True)
        subprocess.run([executable], capture_output=True, text=True, check=True)
    print("PASS trim chains, throwing receiver and argument, catch/finally and atomic")


if __name__ == "__main__":
    main()
