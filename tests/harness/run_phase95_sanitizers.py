"""Check compiler and generated text programs under Linux sanitizers."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"
CASES = ("phase96_join", "phase96_templates", "phase96_scalar", "phase95_format", "phase95_queries", "phase95_qualified",
         "phase95_normalization_hash", "string_method_contract", "unicode_temporary_cleanup")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True,
                        help="Compiler built with build_phase9_asan_compiler.py")
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        for name in CASES:
            source, exe = root / f"{name}.c", root / name
            subprocess.run([args.compiler.resolve(), "--emit-c", FIXTURES / f"{name}.meo", source],
                           env=env, check=True, timeout=120)
            subprocess.run([args.cc.resolve(), "-std=c99", "-O1", "-g", "-DMEO_RUNTIME_VALIDATE",
                            "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                            source, "-lm", "-o", exe], check=True, timeout=180)
            subprocess.run([exe], env=env, check=True, timeout=60)
            print(f"PASS {name}", flush=True)


if __name__ == "__main__":
    main()
