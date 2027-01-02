#!/usr/bin/env python3
"""Check handbook navigation, topic ownership, metadata and local references."""

import argparse
from pathlib import Path
import re
from urllib.parse import unquote


ROOT = Path(__file__).resolve().parent.parent
LINK = re.compile(r"!?\[[^\]]*\]\(([^)\n]+)\)")
HEADING = re.compile(r"^\s{0,3}(#{1,6})\s+(.*?)\s*#*\s*$")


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


def inventory_errors(vocabulary, symbols, declarations, methods, contextual=()):
    """Check lookup coverage against compiler data, without parsing Meo."""
    required = set(re.findall(r'X\("([^"]+)"(?:, \w+)?\)', vocabulary.replace('""', '')))
    required.update(contextual)
    required.update(("?.[", "?.(", "as?"))
    seen = set()
    for line in symbols.splitlines():
        if not line.startswith("- "):
            continue
        if not LINK.search(line):
            yield "unlinked symbol row " + line
        for spelling in re.findall(r"`([^`]+)`", line):
            if spelling == "=>" and "(control-flow.md)" not in line:
                yield "switch arrow must link to control flow"
            if spelling == "do":
                yield "unsupported do loop in symbol index"
            if spelling in seen:
                yield "duplicate symbol " + spelling
            seen.add(spelling)
    for word in sorted(required - seen):
        yield "missing symbol " + word

    expected, actual = set(), set()
    results = {"INTEGER": "int64", "BOOL": "bool", "VOID": "void", "TEXT": "string"}
    for name, kinds, result in re.findall(
            r'\{"(\w+)",\s*([A-Z |]+),\s*\{COLLECTION_\w+,\s*(\w+)\}', declarations):
        receivers = ["LIST", "MAP", "SET"] if kinds == "ALL" else kinds.split("|")
        for receiver in receivers:
            expected.add((receiver.strip().title(), name, results.get(result, result)))
    if not expected:
        yield "collection declaration table unavailable"
    for line in methods.splitlines():
        match = re.match(r"^\| `(\w+)\([^`]*\)` \| ([^|]+) \| (\w+) \|", line)
        if match:
            name, kinds, result = match.groups()
            for kind in kinds.split(", "):
                row = kind, name, result
                if row in actual:
                    yield f"duplicate method {row}"
                actual.add(row)
    for row in sorted(expected - actual):
        yield f"missing method {row}"
    for row in sorted(actual - expected):
        yield f"extra method {row}"



def check(root, current=False):
    docs = root / "docs"
    pages = set(docs.rglob("*.md")) | set((root / "meow/docs").rglob("*.md"))
    paths = pages | {root / "README.md", root / "AGENTS.md", docs / "README.md"}
    if (root / "tools/packages/README.md").is_file():
        paths.add(root / "tools/packages/README.md")
    if (root / "meow/README.md").is_file():
        paths.add(root / "meow/README.md")
    if not current:
        paths.update((root / "meow/plans").rglob("*.md"))
        paths.update((root / "plans").rglob("*.md"))
        for folder in ("examples", "editors", "tests/platform"):
            paths.update(p for p in (root / folder).rglob("README.md")
                         if not {"vendor", "node_modules", "build"} & set(p.parts)
                         and "docs/" in p.read_text(encoding="utf-8"))
    problems = []
    titles = {}
    anchors = {}
    navigation = {}
    revision = re.search(r"(?m)^stdlib_revision\s*=\s*(\d+)",
                         (root / "stdlib/providers.toml").read_text(encoding="utf-8"))[1]
    package_index = docs / "stdlib/packages.md"
    manifests = list((root / "stdlib").glob("*/meo.toml"))
    if manifests:
        paths.add(package_index)
        if package_index.is_file():
            catalog = package_index.read_text(encoding="utf-8")
            imports = re.findall(r"(?m)^\| `std\.([a-z0-9_]+)` \|", catalog)
            if sorted(imports) != sorted(p.parent.name for p in manifests):
                problems.append((package_index, "package directory differs from standard manifests"))
    for source in sorted(paths):
        if not source.is_file():
            problems.append((source, "missing source"))
            continue
        content = source.read_text(encoding="utf-8")
        lines = content.splitlines()
        if source in pages:
            if not lines or not lines[0].startswith("# "):
                problems.append((source, "missing topic title"))
            else:
                topic = lines[0][2:].strip().casefold()
                if topic in titles:
                    problems.append((source, f"duplicate topic also in {titles[topic]}"))
                titles[topic] = source
            if len(lines) < 3 or not re.fullmatch(
                    r"> \*\*Status:\*\* current · \*\*Authority:\*\* .+ · \*\*Owner:\*\* .+", lines[2]):
                problems.append((source, "missing or invalid handbook metadata"))
            if len(lines) > 500:
                print(f"REVIEW {source.relative_to(root)} has {len(lines)} lines")
            if re.search(r"\]\(" + re.escape(source.name) + r"\)", content):
                problems.append((source, "link to same page needs an anchor"))
            if re.match(r"(phase-\d|wave-)", source.name):
                problems.append((source, "use a topic name instead of a development phase"))
            for match in re.finditer(r"(?im)(?:current (?:stdlib|standard library) revision |^stdlib_revision\s*=\s*)(\d+)", content):
                if match[1] != revision:
                    problems.append((source, f"current package revision is {revision}"))
        navigation[source] = set()
        for target, fragment, _ in markdown_link_refs(source):
            target = target.resolve()
            if not target.is_relative_to(root):
                problems.append((source, f"target outside repository {target}"))
                continue
            relative = target.relative_to(root).as_posix()
            if relative.startswith(("docs/history/", "docs/records/", "docs/architecture/")) or relative in {
                    "urgent_refactor.md", "docs/language/syntax.md", "docs/language/master-specification.md"}:
                problems.append((source, f"retired target {relative}"))
            elif not target.exists():
                problems.append((source, f"missing target {relative}"))
            elif fragment and target.suffix.lower() == ".md":
                if target not in anchors:
                    anchors[target] = heading_slugs(target)
                if fragment not in anchors[target]:
                    problems.append((source, f"missing anchor {relative}#{fragment}"))
            elif fragment and target.is_file() and re.fullmatch(r"L\d+", fragment):
                if not 1 <= int(fragment[1:]) <= len(target.read_bytes().splitlines()):
                    problems.append((source, f"invalid source line {relative}#{fragment}"))
            navigation[source].add(target)
    for page in sorted(pages - {docs / "README.md"}):
        folder = page.parent.parent if page.name == "README.md" else page.parent
        index = folder / "README.md"
        if page not in navigation.get(index, set()):
            problems.append((page, f"missing navigation from {index.relative_to(root)}"))
    if (root / "compiler").is_dir():
        sources = [root / "compiler/src/frontend/lexer_vocabulary.h", docs / "language/symbols.md",
                   root / "compiler/src/sema/sema_expressions.c", docs / "language/collections.md"]
        for source in sources:
            if not source.is_file():
                problems.append((source, "missing inventory source"))
        if all(source.is_file() for source in sources):
            contextual = {token for parser in sources[0].parent.glob("parser*.c")
                          for token in re.findall(r'(?:take|expect|is)\(p, "(\w+)"',
                                                  parser.read_text(encoding="utf8"))}
            for error in inventory_errors(*(p.read_text(encoding="utf8") for p in sources),
                                          contextual=contextual):
                problems.append((docs / "language", error))
    return len(paths), problems


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--all", action="store_true", help="Include plans and linked project READMEs (default)")
    parser.add_argument("--current", action="store_true", help="Only the handbook and root entry points")
    args = parser.parse_args()
    count, problems = check(ROOT, args.current)
    for source, problem in problems:
        print(f"{source.relative_to(ROOT)}: {problem}")
    if problems:
        raise SystemExit(1)
    print(f"PASS {count} documentation files, navigation, topics, metadata and links")


if __name__ == "__main__":
    main()
