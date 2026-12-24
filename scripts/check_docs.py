#!/usr/bin/env python3
"""Check all Markdown links, heading anchors and current-to-history links."""

import argparse
from pathlib import Path
import re
from urllib.parse import unquote


ROOT = Path(__file__).resolve().parent.parent
LINK = re.compile(r"!?\[[^\]]*\]\(([^)\n]+)\)")
HEADING = re.compile(r"^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$")
# The archive has no exceptions today. Add (source, target, reason) only when
# a retained historical record cannot be repaired without changing its evidence.
ARCHIVE_EXCEPTIONS = set()


def lines_outside_fences(path):
    in_fence = False
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        if line.strip().startswith("```"):
            in_fence = not in_fence
            continue
        if not in_fence:
            yield line


def link_target(match):
    raw = match.group(1).strip()
    if raw.startswith("<"):
        end = raw.find(">")
        return raw[1:end] if end > 0 else raw
    return raw


def normalize_anchor(value):
    return re.sub(r"[^\w]", "", value.lower(), flags=re.UNICODE)


def heading_slugs(path):
    result = {}
    for line in lines_outside_fences(path):
        for explicit in re.findall(r'<a\s+(?:id|name)="([^"]+)"', line):
            result[explicit] = True
        match = HEADING.match(line)
        if not match:
            continue
        text = match.group(2)
        text = re.sub(r"`([^`]*)`", r"\1", text)
        text = re.sub(r"\[([^\]]+)\]\([^)]*\)", r"\1", text)
        text = re.sub(r"<[^>]+>", "", text).replace("&amp;", "&")
        slug = re.sub(r"[^\w\s-]", "", text.lower(), flags=re.UNICODE).replace(" ", "-")
        slug = normalize_anchor(slug)
        base = slug
        suffix = 0
        while slug in result:
            suffix += 1
            slug = f"{base}-{suffix}"
        result[slug] = True
    return result


def markdown_link_refs(path):
    for line in lines_outside_fences(path):
        for match in LINK.finditer(line):
            target = link_target(match)
            if not target or target.startswith(("http://", "https://", "mailto:")):
                continue
            if re.match(r"^[a-zA-Z][a-zA-Z0-9+.-]*:", target):
                continue
            if target.startswith("#"):
                yield path, unquote(target[1:]), line
                continue
            file_part, _, fragment = target.partition("#")
            yield path.parent / unquote(file_part), unquote(fragment), line


def markdown_links(path):
    """Compatibility helper used by docs_inventory: yield local Path targets."""
    for target, fragment, _ in markdown_link_refs(path):
        if target == path and fragment:
            continue
        yield target


def is_current(source):
    relative = source.relative_to(ROOT).as_posix()
    if relative in {"README.md", "AGENTS.md", "urgent_refactor.md"}:
        return True
    if relative in {"docs/README.md", "docs/roadmap.md"}:
        return True
    return relative.startswith(("docs/guides/", "docs/language/", "docs/architecture/"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--all", action="store_true", help="Compatibility flag; all docs are checked by default")
    parser.add_argument("--current", action="store_true", help="Only check current guides, language and architecture")
    args = parser.parse_args()
    everything = [ROOT / "README.md", ROOT / "AGENTS.md", ROOT / "urgent_refactor.md",
                  *sorted((ROOT / "docs").rglob("*.md"))]
    paths = [path for path in everything if is_current(path)] if args.current else everything
    problems = []
    slug_cache = {}
    for source in paths:
        if not source.is_file():
            problems.append((source, "missing source"))
            continue
        relative_source = source.relative_to(ROOT).as_posix()
        for target, fragment, line in markdown_link_refs(source):
            if not target.exists():
                if (relative_source, target.as_posix()) not in ARCHIVE_EXCEPTIONS:
                    problems.append((source, f"missing target {target}"))
                continue
            if fragment and target.is_file() and target.suffix.lower() == ".md":
                if target not in slug_cache:
                    slug_cache[target] = heading_slugs(target)
                if normalize_anchor(fragment) not in {normalize_anchor(slot) for slot in slug_cache[target]}:
                    problems.append((source, f"missing anchor {target}#{fragment}"))
            try:
                relative_target = target.resolve().relative_to(ROOT.resolve()).as_posix()
            except ValueError:
                continue
            if is_current(source) and relative_target.startswith(("docs/history/", "docs/records/")):
                label = line.lower()
                if not any(word in label for word in ("historical", "history", "evidence", "record", "baseline", "audit", "phase-")):
                    problems.append((source, f"unlabeled historical link {target}"))
    for source, problem in problems:
        print(f"{source.relative_to(ROOT)}: {problem}")
    if problems:
        raise SystemExit(1)
    print(f"PASS {len(paths)} documentation files have valid local targets, anchors and labels")


if __name__ == "__main__":
    main()
