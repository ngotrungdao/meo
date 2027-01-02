#!/usr/bin/env python3
"""Run the Meo VS Code command-provider test with Node or VS Code Electron."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import shutil
import subprocess
import sys


ROOT = TESTS.parent


def node_command():
    selected = os.environ.get("MEO_TEST_NODE")
    if selected:
        environment = os.environ.copy()
        environment["ELECTRON_RUN_AS_NODE"] = "1"
        return [str(Path(selected).resolve(strict=True))], environment
    node = shutil.which("node")
    if node:
        return [node], os.environ.copy()
    if os.name == "nt":
        candidates = [
            Path(os.environ.get("LOCALAPPDATA", "")) / "Programs/Microsoft VS Code/Code.exe",
            Path(os.environ.get("ProgramFiles", "")) / "Microsoft VS Code/Code.exe",
        ]
        for candidate in candidates:
            if candidate.is_file():
                environment = os.environ.copy()
                environment["ELECTRON_RUN_AS_NODE"] = "1"
                return [str(candidate)], environment
    return None, None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    command, environment = node_command()
    if not command:
        print("Meo VS Code command tests require Node or VS Code Electron",
              file=sys.stderr)
        return 2
    subprocess.run([*command, str(Path(__file__).with_name("provider_delegation.js"))],
                   cwd=ROOT, env=environment, check=True)
    command = command + [str(ROOT / "tests/vscode/commands_test.js"),
                         "--compiler", str(args.compiler.resolve())]
    result = subprocess.run(command, cwd=ROOT, env=environment,
                            capture_output=True, text=True, encoding="utf-8",
                            errors="replace")
    if result.stdout:
        print(result.stdout, end="")
    if result.stderr:
        print(result.stderr, end="", file=sys.stderr)
    return result.returncode


if __name__ == "__main__":
    raise SystemExit(main())
