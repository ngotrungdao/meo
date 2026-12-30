"""Run the Phase 31 ownership and cleanup checks serially on one host."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

HERE = TESTS
CHECKS = {
    "buffers": ("language/ownership/buffer_borrows.py", "--only", "project"),
    "workers": ("memory/ownership/ownership_audit_workers.py",),
    "lifetimes": ("memory/ownership/ownership_audit_lifetimes.py",),
    "atomic": ("memory/ownership/ownership_audit_atomic.py",),
    "channels": ("concurrency/channels/check_channels.py",),
    "runtime": ("runtime/cases/run_runtime_cases.py",),
}

# Keep the two repaired cancellation cases and construction-sensitive
# iterator and static initialization probes in the offline selection.
CASES = """
atomic_blocks suspension_weak indexed_expiry async_worker_error
channel_lifetime channel_collections channel_rendezvous channel_cancel
isolates isolate_cancel task_capture_unwind task_failure task_budget_independent
task_cleanup_budget task_lifetime tasks iterator_cancel iterator_resume static_cancel
""".split()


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
        with tempfile.TemporaryDirectory(prefix="meo-phase31-") as scratch:
            if name == "runtime":
                if sys.platform == "win32":
                    options.extend(["--clang", compiler.parent / "llvm/bin/clang.exe",
                                    "--sysroot", compiler.parent / "mingw"])
                else:
                    clang = shutil.which(os.environ.get("MEO_CLANG", "clang"))
                    if not clang:
                        parser.error("set MEO_CLANG to the installed Clang executable")
                    options.extend(["--cc", clang])
                options.extend(["--scratch", scratch, "--smoke", "--test-case", *CASES])
            subprocess.run([sys.executable, "-B", HERE / script, "--compiler", compiler, *options],
                           cwd=HERE.parent, check=True)
        print("PASS", name, flush=True)
    print("PASS Phase 31 offline checks", len(checks))


if __name__ == "__main__":
    main()
