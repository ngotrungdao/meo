#!/usr/bin/env python3
"""Validate that a release tag matches the VS Code extension version."""

import argparse
import json
import os
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", default=os.environ.get("GITHUB_REF_NAME", ""),
                        help="release tag; defaults to GITHUB_REF_NAME")
    args = parser.parse_args()
    package = json.loads(
        (ROOT / "editors/vscode/package.json").read_text(encoding="utf-8"))
    version = package["version"]
    expected = "v" + version
    if args.tag != expected:
        raise SystemExit(
            f"release tag '{args.tag}' does not match VSIX version '{version}' "
            f"(expected '{expected}')")
    print(f"PASS release tag {args.tag} matches VSIX version {version}")


if __name__ == "__main__":
    main()
