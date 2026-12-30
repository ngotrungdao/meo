"""Run Phase 30 project, rejection and cleanup checks serially on one host."""
import argparse
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
# 30.4 also exercises 30.11. The default 30.7 provider never opens sockets.
CHECKS = {
    "30.7": ("phase30_7.py",),
    "30.1": ("phase30.py",),
    **{f"30.{n}": (f"phase30_{n}.py",) for n in (2, 3, 4, 5, 6, 8, 9, 10)},
    "workers": ("phase28d.py", "--only", "allocations"),
    "records": ("struct_data_tests.py",),
    "final": ("final_tests.py",),
    "rejections": ("run_rejection_tests.py",),
    "packages": ("phase20_tests.py",),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", nargs="+", choices=CHECKS)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    checks = args.only or CHECKS
    for name in checks:
        script, *options = CHECKS[name]
        print("RUN", name, flush=True)
        with tempfile.TemporaryDirectory(prefix="meo-phase30-") as scratch:
            if name == "rejections":
                options.extend(["--scratch", scratch])
            subprocess.run([sys.executable, "-B", HERE / script, "--compiler", compiler, *options],
                           cwd=HERE.parents[1], check=True)
        print("PASS", name, flush=True)
    print("PASS Phase 30 offline checks", len(checks))


if __name__ == "__main__":
    main()
