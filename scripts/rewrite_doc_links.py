#!/usr/bin/env python3
"""Rebase Markdown links after the documentation directory moves."""

from pathlib import Path
import json
import posixpath
import re
from urllib.parse import unquote

import check_docs


ROOT = Path(__file__).resolve().parent.parent
LINK = re.compile(r"(!?\[[^\]]*\]\()([^)\n]+)(\))")
OLD_PLATFORM = "docs/architecture/platform-support.md"


def load_moves():
    moves = {}
    for name in ("step2", "step3"):
        data = json.loads((ROOT / f"docs/refactor_move_map_{name}.json").read_text(encoding="utf-8"))
        for move in data["moves"]:
            moves[move["source"]] = move["destination"]
    return moves


def platform_anchor_map():
    result = {}
    for path in sorted((ROOT / "docs/records/platform").glob("*.md")):
        for slug in check_docs.heading_slugs(path):
            result.setdefault(check_docs.normalize_anchor(slug), path.relative_to(ROOT).as_posix())
    return result


def rewrite_target(source_old, source_new, raw, moves, platform_anchors, runtime_files,
                   anchor_redirects):
    stripped = raw.strip()
    if not stripped or stripped.startswith(("#", "http://", "https://", "mailto:")):
        return raw
    if stripped.startswith("<") and stripped.endswith(">"):
        return raw
    target = stripped
    file_part, separator, fragment = target.partition("#")
    normalized_fragment = check_docs.normalize_anchor(fragment)
    already = posixpath.normpath(posixpath.join(posixpath.dirname(source_new), unquote(file_part)))
    if (ROOT / already).exists():
        redirected = anchor_redirects.get((already, normalized_fragment))
        if redirected:
            return posixpath.relpath(redirected, posixpath.dirname(source_new)) + "#" + fragment
        if already == OLD_PLATFORM and fragment and normalized_fragment in platform_anchors:
            relative = posixpath.relpath(platform_anchors[normalized_fragment],
                                         posixpath.dirname(source_new))
            return relative + "#" + fragment
        return raw
    if already in moves:
        new_abs = moves[already]
        relative = posixpath.relpath(new_abs, posixpath.dirname(source_new))
        return relative + (("#" + fragment) if separator else "")
    old_abs = posixpath.normpath(posixpath.join(posixpath.dirname(source_old), unquote(file_part)))
    if old_abs.startswith("../"):
        return raw
    if old_abs == OLD_PLATFORM and fragment and normalized_fragment in platform_anchors:
        new_abs = platform_anchors[normalized_fragment]
        suffix = "#" + fragment if separator else ""
    else:
        if old_abs in moves:
            new_abs = moves[old_abs]
        elif (ROOT / old_abs).exists():
            new_abs = old_abs
        elif old_abs.startswith("runtime/"):
            found = runtime_files.get(posixpath.basename(old_abs))
            if not found:
                return raw
            new_abs = found
        elif old_abs == "compiler/src/codegen/c/emit_c_static_cycles.c":
            new_abs = "compiler/src/effects/sema_initialization.c"
        else:
            return raw
        suffix = ("#" + fragment) if separator else ""
    relative = posixpath.relpath(new_abs, posixpath.dirname(source_new))
    return relative + suffix


def replace_line(line, source_old, source_new, moves, platform_anchors, runtime_files,
                 anchor_redirects):
    def replacement(match):
        raw = match.group(2)
        changed = rewrite_target(source_old, source_new, raw, moves, platform_anchors, runtime_files,
                                 anchor_redirects)
        return match.group(1) + changed + match.group(3)
    return LINK.sub(replacement, line)


def main():
    moves = load_moves()
    reverse = {new: old for old, new in moves.items()}
    moves.setdefault("installation.md", "docs/guides/installation.md")
    moves.setdefault("compiler.md", "docs/architecture/compiler.md")
    moves.setdefault("docs/architecture/macos-lld-trace-audit.md",
                     "docs/records/audits/macos-lld-trace-audit.md")
    platform_anchors = platform_anchor_map()
    anchor_redirects = {}
    for target, new_path in (
        (ROOT / "README.md", ROOT / "docs/guides/installation.md"),
        (ROOT / "docs/roadmap.md", ROOT / "docs/history/legacy-roadmap.md"),
        (ROOT / "urgent_refactor.md", ROOT / "docs/history/urgent-refactor-limitations.md"),
    ):
        existing = {check_docs.normalize_anchor(slot)
                    for slot in check_docs.heading_slugs(target)}
        for slug in check_docs.heading_slugs(new_path):
            normalized = check_docs.normalize_anchor(slug)
            if normalized not in existing:
                anchor_redirects[(target.relative_to(ROOT).as_posix(), normalized)] = \
                    new_path.relative_to(ROOT).as_posix()
    runtime_files = {}
    for path in (ROOT / "runtime").rglob("*.h"):
        runtime_files.setdefault(path.name, path.relative_to(ROOT).as_posix())
    # These files were authored against their new paths after relocation.
    old_source_overrides = {
        "docs/architecture/platform-support.md": "docs/architecture/platform-support.md",
        "docs/guides/examples.md": "README.md",
        **{f"docs/records/platform/{p.name}": OLD_PLATFORM
           for p in (ROOT / "docs/records/platform").glob("*.md")},
    }
    sources = [ROOT / "README.md", ROOT / "AGENTS.md", ROOT / "urgent_refactor.md",
               *sorted((ROOT / "docs").rglob("*.md"))]
    changed_files = 0
    for path in sources:
        relative_new = path.relative_to(ROOT).as_posix()
        relative_old = old_source_overrides.get(relative_new, reverse.get(relative_new, relative_new))
        output = []
        in_fence = False
        changed = False
        for line in path.read_text(encoding="utf-8").splitlines(keepends=True):
            if line.strip().startswith("```"):
                in_fence = not in_fence
                output.append(line)
                continue
            if in_fence:
                output.append(line)
                continue
            new_line = replace_line(line, relative_old, relative_new, moves, platform_anchors,
                                    runtime_files, anchor_redirects)
            changed |= new_line != line
            output.append(new_line)
        if changed:
            path.write_text("".join(output), encoding="utf-8")
            changed_files += 1
    print(f"rewrote links in {changed_files} Markdown files")


if __name__ == "__main__":
    main()
