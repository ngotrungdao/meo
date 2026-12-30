#!/usr/bin/env python3
"""Deterministic resolved-program dumps and consistency checks for phase 11.12."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import hashlib
import json
import subprocess


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--save", type=Path, required=True)
    args = parser.parse_args()
    args.save = args.save.resolve()
    args.save.mkdir(parents=True)
    cases = {
        "suspension_cleanup": (FIXTURES / "concurrency/coroutines/runtime/suspension_cleanup.meo",
                               ["effects operation=yield", "launch=1", "cleanup edge=finally",
                                "temporary=temporary", "lambda="]),
        "suspend_proofs": (FIXTURES / "concurrency/coroutines/runtime/suspend_proofs.meo",
                           ["effects operation=await", "cleanup obligation=owned", "temporary=temporary"]),
        "ownership_interactions": (FIXTURES / "language/ownership/runtime/ownership_interactions.meo",
                                   ["cleanup obligation=owned", "cleanup obligation=weak-alias", "target="]),
        "static_atomic": (FIXTURES / "concurrency/atomic/runtime/static_atomic.meo",
                          ["static-field owner=State", "lifetime=static-initializer", "cleanup obligation="]),
    }
    observations = []
    for name, (source, required) in cases.items():
        directory = args.save / name
        directory.mkdir()
        command = [str(args.probe.resolve()), "--program", str(source)]
        first = subprocess.run(command, cwd=directory, capture_output=True, text=True)
        second = subprocess.run(command, cwd=directory, capture_output=True, text=True)
        if first.returncode or second.returncode:
            raise RuntimeError(f"{name}: dump failed: {first.stderr}{second.stderr}")
        if first.stdout != second.stdout:
            raise RuntimeError(f"{name}: dump is not deterministic")
        if not first.stdout.startswith("typed-program v1\n") or not first.stdout.endswith("end typed-program\n"):
            raise RuntimeError(f"{name}: missing typed-program envelope")
        for marker in ["function name=", "origin=", "stmt kind=", "expr kind=", "cleanup obligation=", *required]:
            if marker not in first.stdout:
                raise RuntimeError(f"{name}: missing {marker!r}")
        if list(directory.iterdir()):
            raise RuntimeError(f"{name}: dump created files: {list(directory.iterdir())}")
        digest = hashlib.sha256(first.stdout.encode()).hexdigest()
        observations.append({"name": name, "sha256": digest, "lines": len(first.stdout.splitlines())})
    (args.save / "phase11_program.json").write_text(
        json.dumps({"observations": observations, "count": len(observations)}, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"PASS {len(observations)} deterministic resolved-program dumps", flush=True)


if __name__ == "__main__":
    main()
