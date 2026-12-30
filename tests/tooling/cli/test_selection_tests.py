#!/usr/bin/env python3
"""Verify focused selection in the current regression harness."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import subprocess
import sys


ROOT = TESTS.parent
RUNNER = ROOT / "tests" / "infrastructure/run.py"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=ROOT / "dist" / "meo.exe")
    compiler = parser.parse_args().compiler.resolve()

    def run(names):
        result = subprocess.run([sys.executable, "-B", str(RUNNER), "--compiler", str(compiler), "--test-case", *names],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace")
        return result.returncode, result.stdout.strip()

    status, text = run(["WEAK_RETURNS", "weak_returns_fault", "weak_lifetime", "unsafe_blocks", "weak_returns"])
    lines = text.splitlines()
    expected = ("weak_returns", "weak_returns_fault", "weak_lifetime", "unsafe_blocks")
    case_lines = [line for line in lines if line.startswith("PASS ") and ", including " in line]
    if (status or len(case_lines) != len(expected)
            or lines.count("PASS allocation accounting detects intentional leaks") != 1
            or any(sum(line.startswith(f"PASS {name}, including ") for line in case_lines) != 1
                   for name in expected)):
        raise RuntimeError(f"Focused test selection ran unexpected cases: {text}")
    for selection in (["weak_returns", "not_a_test"], ["not_a_test"], [""], ["  "], []):
        status, text = run(selection)
        if status == 0 or ("Unknown test case" not in text and "TestCase must contain" not in text):
            raise RuntimeError(f"Focused test selection did not reject invalid input {selection}: {text}")
    print("PASS focused test selection")


if __name__ == "__main__":
    main()
