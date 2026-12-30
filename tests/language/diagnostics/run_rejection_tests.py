#!/usr/bin/env python3
"""Verify compiler rejection diagnostics and output preservation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import sys


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"

from tests.support.test_support import run_command



def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path)
    parser.add_argument("--scratch", type=Path)
    parser.add_argument("--reference", type=Path, help="Compare complete diagnostics with a matched earlier installation")
    parser.add_argument("--list", action="store_true")
    parser.add_argument("--test-case", action="append")
    args = parser.parse_args()
    data = json.loads(Path(__file__).with_name("rejection_cases.json").read_text(encoding="utf-8"))
    ids = [*data["rejections"], "multi-file", *data["modules"]]
    selected = set(args.test_case or ids)
    if selected.difference(ids):
        parser.error(f"unknown cases {sorted(selected.difference(ids))}")
    if args.list:
        print(*[name for name in ids if name in selected], sep="\n")
        return
    if not args.compiler or not args.scratch:
        parser.error("--compiler and --scratch required")
    compiler, scratch = args.compiler.resolve(), args.scratch.resolve()
    scratch.mkdir(exist_ok=True, parents=True)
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
        if name not in selected:
            continue
        status, text = reject(TESTS / data["sources"][name])
        if status != 1 or expected not in text or output.exists():
            raise RuntimeError(f"Unexpected result for {name}: {text}")
        print(f"PASS {name}", flush=True)
    if "multi-file" in selected:
        bad_library = FIXTURES / "language/diagnostics/multifile" / "bad_library.meo"
        good_file = ROOT / "examples" / "01_hello" / "main.meo"
        status, text = reject(good_file, bad_library)
        if status != 1 or f"{bad_library}:2:" not in text or output.exists():
            raise RuntimeError(f"Unexpected multi-file diagnostic: {text}")
        print("PASS multi-file diagnostics identify the source file", flush=True)
    for name, expected in data["modules"].items():
        if name not in selected:
            continue
        source = FIXTURES / "language/modules/projects" / name / "main.meo"
        status, text = reject(source)
        if status != 1 or expected not in text or output.exists():
            raise RuntimeError(f"Unexpected module diagnostic for {name}: {text}")
        print(f"PASS module rejection {name}", flush=True)


if __name__ == "__main__":
    main()
