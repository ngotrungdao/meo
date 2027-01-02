#!/usr/bin/env python3
"""Check single-source rejections and compare effect diagnostics with the CLI."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.language.expression_cases import expression_cases, lifetime_cases

import argparse
import json
import subprocess
import sys


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"


def run(command, cwd):
    result = subprocess.run(command, cwd=cwd, text=True, capture_output=True)
    return result.returncode, result.stdout + result.stderr


def selected(name, expected):
    if name.startswith(("reject_atomic", "reject_suspend", "reject_static_cycle", "reject_static_init")):
        return True
    return any(text in expected for text in (
        "may suspend", "yield is not allowed", "await is not allowed", "send is not allowed",
        "isolate creation", "blocking channel operations", "circular static initialization",
        "without atomic_safe", "is not allowed in static initialization",
    ))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--probe", type=Path, required=True)
    parser.add_argument("--compiler", type=Path)
    parser.add_argument("--save", type=Path, required=True)
    args = parser.parse_args()
    probe = args.probe.resolve()
    compiler = args.compiler.resolve() if args.compiler else None
    args.save = args.save.resolve()
    args.save.mkdir(parents=True)
    cases = json.loads((ROOT / "tests" / "language/diagnostics/rejection_cases.json").read_text(encoding="utf-8"))
    observations = []
    for name, expected in cases["rejections"].items():
        source = TESTS / cases["sources"][name]
        if not source.is_file():
            raise FileNotFoundError(f"{name}: missing input {source}")
        directory = args.save / name
        directory.mkdir()
        code, text = run([str(probe), "--check", str(source)], directory)
        if code != 1 or expected not in text:
            raise RuntimeError(f"{name}: check-only mismatch ({code}): {text}")
        if list(directory.iterdir()):
            raise RuntimeError(f"{name}: check-only path created files: {list(directory.iterdir())}")
        entry = {"name": name, "expected": expected, "check_only": True}
        if compiler and selected(name, expected):
            emitted = directory / "program.c"
            code, text = run([str(compiler), "--emit-c", str(source), str(emitted)], directory)
            if code == 0 or expected not in text:
                raise RuntimeError(f"{name}: CLI mismatch ({code}): {text}")
            entry["cli"] = True
        observations.append(entry)
    if not observations:
        raise RuntimeError("No single-source rejection cases selected")
    for name, program, expected in [*lifetime_cases(), *expression_cases()]:
        directory = args.save / name
        directory.mkdir()
        source = directory / "main.meo"
        source.write_text(program, encoding="utf8")
        code, text = run([str(probe), "--check", str(source)], directory)
        if code != 1 or expected not in text or list(directory.iterdir()) != [source]:
            raise RuntimeError((name, program, code, text))
        observations.append({"name": name, "expected": expected, "check_only": True})
    unreachable = args.save / "unreachable"
    unreachable.mkdir()
    source = unreachable / "unreachable.meo"
    source.write_text("void dead() { atomic { yield(); } }\nvoid main() {}\n", encoding="utf-8")
    code, text = run([str(probe), "--check", str(source)], unreachable)
    if code == 0 or "yield is not allowed in atomic blocks" not in text:
        raise RuntimeError(f"unreachable effect was not checked: {text}")
    if list(unreachable.iterdir()) != [source]:
        raise RuntimeError("unreachable check created output")
    observations.append({"name": "unreachable_effect", "check_only": True})
    cycle = args.save / "unreachable_cycle"
    cycle.mkdir()
    source = cycle / "unreachable_cycle.meo"
    source.write_text(
        "class Cycle { static int64 aValue = Cycle.bValue; static int64 bValue = Cycle.aValue; }\nvoid main() {}\n",
        encoding="utf-8",
    )
    code, text = run([str(probe), "--check", str(source)], cycle)
    if code == 0 or "circular static initialization" not in text:
        raise RuntimeError(f"unreachable cycle was not checked: {text}")
    observations.append({"name": "unreachable_cycle", "check_only": True})
    (args.save / "phase11_effects.json").write_text(
        json.dumps({"observations": observations, "count": len(observations)}, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"PASS {len(observations)} check-only diagnostics with effect and static-cycle comparisons", flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        print(error, file=sys.stderr)
        raise
