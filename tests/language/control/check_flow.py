"""Run chained trim, exception ordering and atomic/finally flow."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.compiler import probe_command


import argparse
import subprocess
import tempfile

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    cc = probe_command(args.compiler, args.cc)
    with tempfile.TemporaryDirectory() as directory:
        generated = Path(directory) / "flow.c"
        executable = Path(directory) / ("flow-check" + args.compiler.suffix)
        source = ROOT / "tests/language/control/runtime/phase9_trim_flow.meo"
        result = subprocess.run([args.compiler.resolve(), "--emit-c", source, generated],
                                capture_output=True, text=True)
        assert result.returncode == 0, result.stderr
        subprocess.run([*cc, "-std=c99", generated, "-lm", "-o", executable],
                       capture_output=True, text=True, check=True)
        subprocess.run([executable], capture_output=True, text=True, check=True)
    print("PASS trim chains, throwing receiver and argument, catch/finally and atomic")


if __name__ == "__main__":
    main()
