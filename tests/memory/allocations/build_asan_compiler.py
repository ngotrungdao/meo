"""Build a disposable Linux compiler with address and leak sanitizers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import subprocess
import tempfile
import sys

ROOT = TESTS.parent
import build  # noqa: E402


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    if sys.platform != "linux":
        raise RuntimeError("Linux only")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    # A path comparison with /usr/bin/clang misses resolved versioned tools.
    # Pass an explicit compiler to the normal builder and verify instrumentation.
    with tempfile.TemporaryDirectory(dir=args.output.parent) as directory:
        clang = Path(directory) / "clang"
        clang.write_text('#!/bin/sh\nexec /usr/bin/clang -fsanitize=address -fno-omit-frame-pointer "$@"\n')
        clang.chmod(0o700)
        build.build_linux(clang, args.output)
    symbols = subprocess.check_output(["nm", args.output])
    if b"__asan_init" not in symbols:
        raise RuntimeError(f"Missing ASan instrumentation in {args.output}")


if __name__ == "__main__":
    main()
