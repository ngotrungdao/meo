#!/usr/bin/env python3
"""Verify compiler rejection diagnostics and output preservation."""

import argparse
import json
from pathlib import Path
import sys


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"
sys.path.insert(0, str(FIXTURES))
from test_support import run_command


WEAK_RETURNS = {
    "reject_weak_return_mismatch",
    "reject_weak_return_callable_mismatch",
    "reject_weak_return_override",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--scratch", type=Path, required=True)
    parser.add_argument("--reference", type=Path, help="Compare complete diagnostics with a matched earlier installation")
    args = parser.parse_args()
    compiler, scratch = args.compiler.resolve(), args.scratch.resolve()
    data = json.loads(Path(__file__).with_name("rejection_cases.json").read_text(encoding="utf-8"))
    output = scratch / "rejected.c"
    reference = args.reference.resolve() if args.reference else None

    def reject(*sources):
        def emit(tool):
            status, message = run_command([tool, "--emit-c", *sources, output], scratch)
            # A diagnostic may originate in the installed library itself.
            # Preserve its relative file name, line number and full message.
            library = tool.parent / "stdlib"
            for prefix in (str(library), library.as_posix()):
                message = message.replace(prefix, "<stdlib>")
            return status, message

        actual = emit(compiler)
        if reference:
            if output.exists():
                raise RuntimeError(f"Candidate published rejected output for {sources}")
            previous = emit(reference)
            if actual != previous:
                raise RuntimeError(f"Diagnostic changed for {sources}: {previous!r} -> {actual!r}")
        return actual

    for name, expected in data["rejections"].items():
        root = ROOT / "tests" / "runtime" / "weak_returns" if name in WEAK_RETURNS else FIXTURES
        status, text = reject(root / (name + ".vo4"))
        if status != 1 or expected not in text or output.exists():
            raise RuntimeError(f"Unexpected result for {name}: {text}")
        print(f"PASS {name}", flush=True)
    bad_library = FIXTURES / "multifile" / "bad_library.vo4"
    good_file = ROOT / "examples" / "01_hello" / "main.vo4"
    status, text = reject(good_file, bad_library)
    if status != 1 or f"{bad_library}:2:" not in text or output.exists():
        raise RuntimeError(f"Unexpected multi-file diagnostic: {text}")
    print("PASS multi-file diagnostics identify the source file", flush=True)
    for name, expected in data["modules"].items():
        source = FIXTURES / "modules" / name / "main.vo4"
        status, text = reject(source)
        if status != 1 or expected not in text or output.exists():
            raise RuntimeError(f"Unexpected module diagnostic for {name}: {text}")
        print(f"PASS module rejection {name}", flush=True)


if __name__ == "__main__":
    main()
