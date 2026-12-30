"""Check counted string searches, evaluation order and name resolution."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


from tests.support.compiler import toolchain

import argparse
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, help="Override the compiler selected for C probes")
    args = parser.parse_args()
    cases = Path(__file__).resolve().parent / "runtime"
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        cc = toolchain(args.compiler.resolve())
        if args.cc:
            cc[0] = args.cc.resolve()
        for source in (cases / "phase9_contains_package.meo", cases / "phase9_contains_counted.meo"):
            name = source.stem
            c, executable = root / f"{name}.c", root / f"{name}.exe"
            subprocess.run([args.compiler.resolve(), "--emit-c", source, c],
                           check=True, timeout=60)
            subprocess.run([*cc, "-std=c99", c, "-lm", "-o", executable],
                           check=True, timeout=60)
            subprocess.run([executable], check=True, timeout=60)
    print("PASS counted UTF-8, evaluation order, qualified and same-named user calls")


if __name__ == "__main__":
    main()
