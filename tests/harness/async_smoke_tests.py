#!/usr/bin/env python3
"""Run the non-network async/concurrency smoke matrix through the runtime harness."""

import argparse
from pathlib import Path
import subprocess
import sys


ROOT = Path(__file__).resolve().parents[2]
HARNESS = Path(__file__).with_name("run_runtime_cases.py")
CASES = (
    "async_provider", "async_capacity", "async_relief", "async_stream",
    "async_child", "async_console", "async_operation", "async_backend",
    "async_file", "async_file_pool", "async_library", "async_worker_error",
    "callback_int64", "retained_callback", "tasks", "task_lifetime",
    "task_failure", "channel_lifetime", "channel_rendezvous",
    "channel_collections", "channel_generic_tokens", "channel_isolates",
    "atomic_blocks", "atomic_channels",
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--scratch", type=Path, required=True)
    args = parser.parse_args()
    scratch = args.scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    command = [
        sys.executable, str(HARNESS),
        "--compiler", str(args.compiler.resolve()),
        "--scratch", str(scratch),
        "--smoke",
        "--test-case", *CASES,
    ]
    if sys.platform == "darwin":
        command.extend(["--cc", str(args.cc.resolve())])
    else:
        command.extend(["--clang", str(args.cc.resolve())])
    if sys.platform == "win32":
        sysroot = args.cc.resolve().parent.parent.parent / "mingw"
        if not sysroot.is_dir():
            raise RuntimeError(f"Windows async smoke requires MinGW sysroot: {sysroot}")
        command.extend(["--sysroot", str(sysroot)])
    result = subprocess.run(command, cwd=ROOT)
    if result.returncode:
        return result.returncode
    print("PASS non-network async runtime smoke")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
