#!/usr/bin/env python3
"""Generate the documentation inventory used by the docs refactor."""

from collections import defaultdict
import hashlib
import json
from pathlib import Path
import sys


ROOT = Path(__file__).resolve().parent.parent
DOCS = ROOT / "docs"
OUT = DOCS / "documentation_inventory.json"
sys.path.insert(0, str(ROOT / "scripts"))
from check_docs import markdown_links


LANGUAGE = {
    "master-specification.md", "v1-specification.md", "syntax.md", "ownership.md",
    "types.md", "type-capabilities.md", "collections.md", "iteration.md",
    "control-flow.md", "functions-and-closures.md", "classes-and-modules.md",
    "concurrency.md", "io-and-native.md", "async-runtime.md", "native-packages.md",
    "native-results.md", "class-copy-and-field-prefixes.md", "callable-contracts.md",
    "core-library-boundary.md", "core-packages.md", "string-call-resolution.md",
    "string-primitives.md", "improvements.md",
}

ARCHITECTURE = {
    "implementation/compiler.md": "architecture/compiler.md",
    "implementation/runtime.md": "architecture/runtime.md",
    "implementation/platform-support.md": "architecture/platform-support.md",
    "design/filesystem-adapters.md": "architecture/filesystem-adapters.md",
}

AUDITS = {
    "design/c-interop-audit.md": ("evidence", "native interoperability"),
    "design/c-interop-plan.md": ("historical-design", "native interoperability"),
    "design/collection-extraction.md": ("historical-design", "collections/stdlib boundary"),
    "design/console-process-audit.md": ("evidence", "console/process"),
    "design/filesystem-audit.md": ("evidence", "filesystem"),
    "design/l88-tcp-lifecycle.md": ("evidence", "networking"),
    "design/native-cancellation-audit.md": ("evidence", "native cancellation"),
    "design/native-package-audit.md": ("evidence", "native packages"),
    "design/remaining-stdlib-boundary.md": ("research", "core/stdlib boundary"),
    "design/string-conversion-audit.md": ("evidence", "strings"),
    "design/string-owned-results.md": ("evidence", "strings"),
    "design/type-classification.md": ("evidence", "types"),
    "design/v1-library-baseline.md": ("evidence", "V1/library compatibility"),
    "implementation/macos-lld-trace-audit.md": ("evidence", "macOS linker"),
}

OVERLAPS = {
    "design/master-specification.md": ["design/v1-specification.md", "design/syntax.md"],
    "design/v1-specification.md": ["design/master-specification.md", "design/v1-library-baseline.md"],
    "design/v1-library-baseline.md": ["design/v1-specification.md", "design/core-packages.md"],
    "design/core-packages.md": ["design/core-library-boundary.md", "design/remaining-stdlib-boundary.md"],
    "design/core-library-boundary.md": ["design/core-packages.md", "design/remaining-stdlib-boundary.md"],
    "design/remaining-stdlib-boundary.md": ["design/core-library-boundary.md", "design/core-packages.md"],
    "design/string-primitives.md": ["design/string-owned-results.md", "design/string-conversion-audit.md"],
    "design/string-owned-results.md": ["design/string-primitives.md", "design/string-conversion-audit.md"],
    "design/string-conversion-audit.md": ["design/string-primitives.md", "design/string-owned-results.md"],
    "design/platform-support.md": ["design/phase-10-verification.md", "design/phase-11-baseline.md"],
    "implementation/platform-support.md": ["design/phase-10-verification.md", "design/phase-11-baseline.md",
                                            "design/phase-11-stabilization.md"],
    "docs/roadmap.md": ["docs/roadmap_LEGACY.md", "docs/clean_house_1.md"],
    "docs/roadmap_LEGACY.md": ["docs/roadmap.md", "docs/clean_house_1.md"],
    "docs/clean_house_1.md": ["docs/roadmap.md", "docs/roadmap_LEGACY.md"],
}


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def repository_path(path):
    if path.startswith(("docs/", "README.md", "AGENTS.md", "urgent_refactor.md")):
        return path
    return "docs/" + path


def classify(relative):
    """Return authority, status, subsystem, kind, destination for a repository path."""
    if relative.startswith("docs/records/") or relative.startswith("docs/history/"):
        historical = relative != "docs/records/README.md"
        return ("evidence" if historical else "navigation", "historical" if historical else "active",
                "historical records" if historical else "documentation", "record", relative)
    if relative.startswith("docs/guides/"):
        return "current-guide", "active", "guide", "guide", relative
    if relative.startswith("docs/language/"):
        return "normative", "active", "language design", "language-rule", relative
    if relative.startswith("docs/architecture/"):
        return "current-architecture", "active", "compiler/driver/runtime", "architecture", relative
    if relative in ("README.md", "AGENTS.md", "urgent_refactor.md"):
        if relative == "urgent_refactor.md":
            return "process", "active", "documentation refactor", "work-order", relative
        return "navigation/instructions", "active", "project entry", "entry-point", relative
    under = relative[len("docs/"):] if relative.startswith("docs/") else relative
    name = Path(under).name
    if under == "README.md":
        return "navigation", "active", "documentation navigation", "index", "docs/README.md"
    if under == "installation.md":
        return "current-guide", "active", "installation/build", "guide", "docs/guides/installation.md"
    if under == "status.md":
        return "current-guide", "active", "implementation status", "guide", "docs/guides/status.md"
    if under == "roadmap.md":
        return "process", "active", "phase planning", "roadmap", "docs/roadmap.md"
    if under == "clean_house_1.md":
        return "process", "complete", "phase planning", "work-order", "docs/records/phase-11/clean_house_1.md"
    if under == "roadmap_LEGACY.md":
        return "historical-design", "legacy", "phase planning", "roadmap", "docs/history/legacy-roadmap.md"
    if under.startswith("history/"):
        return "provenance", "historical", "decision history", "history", "docs/" + under
    if under.startswith("design/phase-9-"):
        return "evidence", "historical", "phase 9", "phase-record", "docs/records/phase-9/" + name
    if under.startswith("design/phase-10-"):
        return "evidence", "historical", "phase 10", "phase-record", "docs/records/phase-10/" + name
    if under.startswith("design/phase-11-"):
        if name == "phase-11-verification.md":
            return "verification", "active", "verification", "guide", "docs/guides/verification.md"
        if name == "phase-11-stabilization.md":
            return "verification", "active", "stabilization", "guide", "docs/guides/stabilization.md"
        return "evidence", "historical", "phase 11", "phase-record", "docs/records/phase-11/" + name
    if under in ARCHITECTURE:
        return "current-architecture", "active", "compiler/driver/runtime", "architecture", "docs/" + ARCHITECTURE[under]
    if under.startswith("design/") and name in LANGUAGE:
        destination = "docs/language/" + ("specification.md" if name == "v1-specification.md" else name)
        return "normative", "active", "language design", "language-rule", destination
    if under in AUDITS:
        authority, subsystem = AUDITS[under]
        return authority, "historical", subsystem, "audit/research", "docs/records/audits/" + name
    raise ValueError("unclassified documentation: " + relative)


def main():
    files = sorted(p for p in DOCS.rglob("*") if p.is_file() and p.name != OUT.name)
    entries = [ROOT / name for name in ("README.md", "AGENTS.md", "urgent_refactor.md")]
    entries += files
    inbound = defaultdict(int)
    for source in [ROOT / "README.md", ROOT / "AGENTS.md", ROOT / "urgent_refactor.md",
                   *sorted(DOCS.rglob("*.md"))]:
        for target in markdown_links(source):
            try:
                resolved = target.resolve().relative_to(ROOT.resolve()).as_posix()
            except ValueError:
                continue
            inbound[resolved] += 1
    records = []
    for path in entries:
        relative = path.relative_to(ROOT).as_posix()
        authority, status, subsystem, kind, destination = classify(relative)
        overlaps = OVERLAPS.get(relative, OVERLAPS.get(relative.removeprefix("docs/"), []))
        records.append({
            "path": relative,
            "bytes": path.stat().st_size,
            "sha256": sha256(path),
            "kind": kind,
            "authority": authority,
            "status": status,
            "subsystem": subsystem,
            "destination": destination,
            "inbound_links": inbound.get(relative, 0),
            "overlaps_with": [repository_path(overlap) for overlap in overlaps],
        })
    manifest = {
        "schema": 1,
        "description": "Step 1 inventory for the documentation information-architecture refactor.",
        "generated_exclusions": [
            {"path": "docs/documentation_inventory.json", "reason": "this generated inventory"}
        ],
        "counts": {
            "files": len(records),
            "markdown": sum(1 for p in records if p["path"].endswith(".md")),
            "historical_or_legacy": sum(1 for p in records if p["status"] in ("historical", "legacy", "complete")),
            "active": sum(1 for p in records if p["status"] == "active"),
        },
        "entries": records,
    }
    OUT.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    print(f"Wrote {OUT.relative_to(ROOT)}: {len(records)} files")


if __name__ == "__main__":
    main()
