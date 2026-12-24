#!/usr/bin/env python3
"""Check local Markdown links in current documentation entry points."""

import argparse
from pathlib import Path
import re
from urllib.parse import unquote


ROOT = Path(__file__).resolve().parent.parent
CURRENT = (
    "README.md", "AGENTS.md", "docs/README.md", "docs/installation.md", "docs/status.md",
    "docs/design/v1-specification.md", "docs/design/phase-11-documentation.md",
    "docs/design/phase-11-verification.md", "docs/design/phase-11-distribution.md",
    "docs/design/phase-11-driver.md", "docs/design/phase-11-analysis.md",
    "docs/design/phase-11-stabilization.md",
    "docs/implementation/compiler.md", "docs/implementation/platform-support.md",
)
LINK = re.compile(r"!?\[[^\]]*\]\(([^)\n]+)\)")


def markdown_links(path):
    text = path.read_text(encoding="utf-8", errors="replace")
    in_fence = False
    for line in text.splitlines():
        if line.strip().startswith("```"):
            in_fence = not in_fence
            continue
        if in_fence:
            continue
        for match in LINK.finditer(line):
            target = match.group(1).strip().split()[0].strip("<>")
            if not target or target.startswith(("#", "http://", "https://", "mailto:")):
                continue
            target = unquote(target.split("#", 1)[0])
            yield path.parent / target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--all", action="store_true", help="Check every Markdown file under docs")
    args = parser.parse_args()
    paths = [ROOT / name for name in CURRENT] if not args.all else [ROOT / "README.md", *sorted((ROOT / "docs").rglob("*.md"))]
    missing = []
    for source in paths:
        if not source.is_file():
            missing.append((source, "missing source"))
            continue
        for target in markdown_links(source):
            if not target.resolve().exists():
                missing.append((source, target))
    for source, target in missing:
        print(f"{source.relative_to(ROOT)} -> {target}")
    if missing:
        raise SystemExit(1)
    print(f"PASS {len(paths)} documentation files have local targets")


if __name__ == "__main__":
    main()
