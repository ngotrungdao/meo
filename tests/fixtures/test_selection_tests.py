#!/usr/bin/env python3
"""Verify focused selection in the current regression harness."""

from pathlib import Path
import shutil
import subprocess


ROOT = Path(__file__).resolve().parents[2]
RUNNER = ROOT / "tests" / "harness" / "run.ps1"


def main():
    powershell = shutil.which("powershell")
    if not powershell:
        raise RuntimeError("Focused selection tests require Windows PowerShell until the main harness is migrated")
    runner = str(RUNNER).replace("'", "''")

    def run(names):
        arguments = ", ".join("'" + name.replace("'", "''") + "'" for name in names)
        command = f"$ErrorActionPreference = 'Stop'; & '{runner}' -TestCase @({arguments})"
        result = subprocess.run([powershell, "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", command],
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                encoding="utf-8", errors="replace")
        return result.returncode, result.stdout.strip()

    status, text = run(["weak_returns", "weak_returns_fault", "weak_lifetime", "unsafe_blocks", "weak_returns"])
    lines = text.splitlines()
    expected = ("weak_returns", "weak_returns_fault", "weak_lifetime", "unsafe_blocks")
    if (status or len(lines) != 5
            or lines.count("PASS allocation accounting detects intentional leaks") != 1
            or any(sum(line.startswith(f"PASS {name}, including ") for line in lines) != 1 for name in expected)):
        raise RuntimeError(f"Focused test selection ran unexpected cases: {text}")
    for selection in (["weak_returns", "not_a_test"], ["not_a_test"], [""], []):
        status, text = run(selection)
        if status == 0 or ("Unknown test case" not in text and "TestCase must contain" not in text):
            raise RuntimeError(f"Focused test selection did not reject invalid input {selection}: {text}")
    print("PASS focused test selection")


if __name__ == "__main__":
    main()
