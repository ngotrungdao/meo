"""Run Phase 30 project, rejection and cleanup checks serially on one host."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import subprocess
import sys
import tempfile

HERE = TESTS
# 30.4 also exercises 30.11. The default 30.7 provider never opens sockets.
CHECKS = {
    "30.7": ("stdlib/network/tls_session.py",),
    "30.1": ("concurrency/channels/receive_result.py",),
    "30.2": ("language/control/restricted_calls.py",),
    "30.3": ("language/records/destruction_effects.py",),
    "30.4": ("language/ownership/buffer_borrows.py",),
    "30.5": ("language/functions/capture_payloads.py",),
    "30.6": ("concurrency/channels/completion_types.py",),
    "30.8": ("language/records/record_copy.py",),
    "30.9": ("language/nullable/optional_calls.py",),
    "30.10": ("language/numbers/enum_conversions.py",),
    "workers": ("interop/resources/permanent_fields.py", "--only", "allocations"),
    "records": ("language/records/struct_data_tests.py",),
    "final": ("language/variables/final_tests.py",),
    "rejections": ("language/diagnostics/run_rejection_tests.py",),
    "packages": ("stdlib/packages/installed_packages_tests.py",),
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
                           cwd=HERE.parent, check=True)
        print("PASS", name, flush=True)
    print("PASS Phase 30 offline checks", len(checks))


if __name__ == "__main__":
    main()
