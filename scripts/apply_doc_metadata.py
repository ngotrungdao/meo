#!/usr/bin/env python3
"""Apply uniform status headers to current and historical Markdown documents."""

import os
from pathlib import Path
import re


ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"

CURRENT = {
    "docs/README.md": ("navigation", "documentation navigation"),
    "docs/roadmap.md": ("phase planning", "roadmap and work order"),
    "docs/guides/installation.md": ("installation/build procedure", "tooling and distribution"),
    "docs/guides/status.md": ("current implementation status", "language implementation"),
    "docs/guides/verification.md": ("verification procedure", "verification"),
    "docs/guides/stabilization.md": ("stabilization verification record", "verification"),
    "docs/guides/examples.md": ("example catalogue", "examples"),
    "docs/guides/contributing.md": ("contributor procedure", "repository workflow"),
}
OWNERS = {
    "syntax.md": "syntax", "ownership.md": "ownership", "types.md": "types",
    "type-capabilities.md": "type capabilities", "collections.md": "collections",
    "iteration.md": "iteration and collections", "control-flow.md": "control flow",
    "functions-and-closures.md": "functions and closures",
    "classes-and-modules.md": "classes and modules", "concurrency.md": "concurrency",
    "io-and-native.md": "I/O and native interop", "async-runtime.md": "asynchronous runtime",
    "native-packages.md": "native packages", "native-results.md": "native interoperability",
    "class-copy-and-field-prefixes.md": "class copying", "callable-contracts.md": "callables",
    "core-library-boundary.md": "core/library boundary", "core-packages.md": "standard packages",
    "string-call-resolution.md": "strings", "string-primitives.md": "strings",
    "improvements.md": "design review", "master-specification.md": "language design",
    "specification.md": "language design",
}
ARCHITECTURE = {
    "compiler.md": "compiler", "runtime.md": "runtime", "platform-support.md": "platforms",
    "filesystem-adapters.md": "filesystem",
}
PROPOSED = {
    "docs/architecture/cli-and-project-workflow.md": (
        "partially implemented", "developer tooling design", "driver and CLI"),
    "docs/architecture/debugger-roadmap.md": (
        "proposed", "debugger architecture roadmap", "developer tooling"),
}


def standard_banner(path):
    inst = os.path.relpath(DOCS / "guides/installation.md", path.parent).replace(os.sep, "/")
    spec = os.path.relpath(DOCS / "language/specification.md", path.parent).replace(os.sep, "/")
    return ("> **Historical record.** This file preserves evidence or instructions for a past "
            "revision. Current installation and build commands are in the "
            f"[installation guide]({inst}); current language rules start at the "
            f"[language specification]({spec}). Paths or commands below are historical.")


def split_header(path, historical):
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or not lines[0].startswith("# "):
        raise ValueError("missing H1: " + str(path))
    title = lines[0]
    i = 1
    while i < len(lines) and not lines[i].strip():
        i += 1
    leading_quote = None
    if historical and i < len(lines) and lines[i].startswith(">"):
        j = i
        quote = []
        while j < len(lines) and lines[j].startswith(">"):
            quote.append(lines[j])
            j += 1
        leading_quote = "\n".join(quote)
        i = j
    elif historical and i < len(lines) and lines[i].startswith("**Historical record.**"):
        leading_quote = lines[i]
        i += 1
    elif not historical and i < len(lines) and lines[i].startswith("> **Status:**"):
        leading_quote = lines[i]
        i += 1
    while i < len(lines) and not lines[i].strip():
        i += 1
    return title, lines[i:], leading_quote


def main():
    changed = 0
    for path in sorted(DOCS.rglob("*.md")):
        relative = path.relative_to(ROOT).as_posix()
        historical = (relative.startswith(("docs/records/", "docs/history/"))
                      and relative != "docs/records/README.md")
        title, body, old = split_header(path, historical)
        if historical:
            extras = []
            if relative == "docs/history/decisions.md":
                extras = [
                    "Later corrections, including the class static strong root exception, are recorded in the "
                    "[corrected specification](../language/master-specification.md)."
                ]
            elif relative == "docs/history/strong-weak-embedded.md":
                extras = [
                    "This overview predates the approved class static strong root exception. Use the "
                    "[ownership guide](../language/ownership.md) for current design; the text below is retained for context."
                ]
            header = standard_banner(path)
            if extras:
                existing_body = "\n".join(body)
                missing = [extra for extra in extras if extra not in existing_body]
                if missing:
                    header += "\n\n" + "\n\n".join(missing)
        else:
            if relative in PROPOSED:
                status, authority, owner = PROPOSED[relative]
            elif relative in CURRENT:
                authority, owner = CURRENT[relative]
                status = "current"
            elif relative.startswith("docs/language/"):
                authority = "normative language design"
                owner = OWNERS.get(path.name, "language design")
                status = "current"
            elif relative.startswith("docs/architecture/"):
                authority = "current architecture"
                owner = ARCHITECTURE.get(path.name, "architecture")
                status = "current"
            elif relative == "docs/records/README.md":
                authority, owner = "records navigation", "documentation"
                status = "current"
            else:
                raise ValueError("unclassified current document: " + relative)
            header = f"> **Status:** {status} · **Authority:** {authority} · **Owner:** {owner}"
        new = title + "\n\n" + header + "\n\n" + "\n".join(body).rstrip() + "\n"
        if new != path.read_text(encoding="utf-8"):
            path.write_text(new, encoding="utf-8")
            changed += 1
    print(f"updated metadata in {changed} Markdown files")


if __name__ == "__main__":
    main()
