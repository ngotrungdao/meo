#!/usr/bin/env python3
"""Run the lightweight verification tier from the published test inventory."""

import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
INVENTORY = ROOT / "tests" / "test_inventory.json"


def load_entries():
    return json.loads(INVENTORY.read_text(encoding="utf-8"))["entries"]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tier", default="quick")
    parser.add_argument("--list", action="store_true", help="List inventory entries without running")
    parser.add_argument("--compiler", type=Path, default=ROOT / "dist" / "meo.exe")
    parser.add_argument("--cc", type=Path, default=ROOT / "dist" / "llvm" / "bin" / "clang.exe")
    parser.add_argument("--evidence", type=Path,
                        default=Path(tempfile.gettempdir()) / "meo-test-evidence")
    parser.add_argument("--vsix", type=Path)
    parser.add_argument("--code", type=Path)
    args = parser.parse_args()
    entries = [entry for entry in load_entries() if entry["tier"] == args.tier]
    if not entries:
        parser.error("unknown or empty tier: " + args.tier)
    if args.list:
        for entry in entries:
            print(f"{entry['id']} | {entry['cost']} | {entry['subsystem']} | {entry['expected']}")
        return 0
    args.evidence.mkdir(parents=True, exist_ok=True)
    scratch = args.evidence / "scratch"
    scratch.mkdir(parents=True, exist_ok=True)
    values = {
        "python": sys.executable, "root": str(ROOT), "compiler": str(args.compiler.resolve()),
        "cc": str(args.cc.resolve()), "install": str(args.compiler.resolve().parent),
        "stdlib": str(args.compiler.resolve().parent / "stdlib"), "dist": str(ROOT / "dist"),
        "scratch": str(scratch),
    }
    if args.tier == "engine":
        values["lldb"] = subprocess.check_output(
            [values["compiler"], "debug", "--adapter-path"], text=True).strip()
    if args.tier == "editor":
        if not args.code or not args.vsix:
            parser.error("editor tier needs --code and --vsix")
        values.update(code=str(args.code.resolve()), vsix=str(args.vsix.resolve()))
    for entry in entries:
        command = [argument.format(**values) for argument in entry["command"]]
        result = subprocess.run(command, cwd=ROOT, capture_output=True, text=True)
        if result.stdout:
            print(result.stdout, end="")
        if result.stderr:
            print(result.stderr, end="", file=sys.stderr)
        if result.returncode:
            log = args.evidence / "first-failure.log"
            log.write_text(json.dumps({
                "id": entry["id"], "command": command, "returncode": result.returncode,
                "stdout": result.stdout, "stderr": result.stderr, "expected": entry["expected"],
            }, indent=2) + "\n", encoding="utf-8")
            print(f"FAIL {entry['id']} (exit {result.returncode}); evidence retained at {log}", file=sys.stderr)
            return result.returncode or 1
        print(f"PASS {entry['id']}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
