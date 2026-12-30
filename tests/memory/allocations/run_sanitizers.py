"""Check compiler and generated text programs under Linux sanitizers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import subprocess
import tempfile


FIXTURES = TESTS
CASES = ("phase96_join", "phase96_templates", "phase96_scalar", "phase95_format", "phase95_queries", "phase95_qualified",
         "phase95_normalization_hash", "string_method_contract", "unicode_temporary_cleanup")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True,
                        help="Compiler built with build_asan_compiler.py")
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    if b"__asan_init" not in subprocess.check_output(["nm", args.compiler]):
        parser.error("--compiler must be instrumented with ASan")
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for name in CASES:
            source, exe = root / f"{name}.c", root / name
            subprocess.run([args.compiler.resolve(), "--emit-c", input_path(f'{name}.meo'), source],
                           env=env, check=True, timeout=120)
            subprocess.run([args.cc.resolve(), "-std=c99", "-O1", "-g", "-DMEO_RUNTIME_VALIDATE",
                            "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                            source, "-lm", "-o", exe], check=True, timeout=180)
            subprocess.run([exe], env=env, check=True, timeout=60)
            print(f"PASS {name}", flush=True)


if __name__ == "__main__":
    main()
