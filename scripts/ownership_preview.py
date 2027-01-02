"""Read-only Phase 45 inventory and staged declaration preview.

This pass preserves symbol spellings for review. No source files are written
in place. A candidate compiler must still validate each project, including
generic instantiations, named arguments and foreign interfaces.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
TOKEN = re.compile(r'//[^\r\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'
                   r"`(?:\\.|[^`\\])*`|'(?:\\.|[^'\\])*'|\w+|\?\.|\S", re.S)
ROLE = {"s": "own", "w": "weak", "e": "embed"}
NAME = re.compile(r"(_?)([vswe])_(\w+)")


def type_start(words, end):
    """Walk a qualified, possibly nested generic type backwards."""
    i = end - 1
    if i >= 0 and words[i] == "?":
        i -= 1
    if i >= 0 and words[i] == ">":
        depth = 1
        i -= 1
        while i >= 0 and depth:
            depth += (words[i] == ">") - (words[i] == "<")
            i -= 1
        if depth:
            return None
    if i < 0 or not words[i].isidentifier():
        return None
    while i >= 2 and words[i - 1] == "." and words[i - 2].isidentifier():
        i -= 2
    return i


def preview(source):
    tokens = [m for m in TOKEN.finditer(source) if not m[0].startswith(("//", "/*"))]
    words = [m[0] for m in tokens]
    edits, review, names = {}, [], {}
    for i, word in enumerate(words):
        match = NAME.fullmatch(word)
        if not match:
            if word.startswith("`") and "${" in word:
                review.append((tokens[i].start(), "interpolation"))
            continue
        private, role, stem = match.groups()
        names.setdefault(private + stem, set()).add(word)
        if role == "v":
            continue
        start = type_start(words, i)
        if start is None or words[start] in {
                "return", "throw", "await", "in", "case", "new", "is", "as",
                "else", "break", "continue", "yield", "switch", "transfer", "dependsOn"}:
            continue
        if start and words[start - 1] not in {
                "{", "}", ";", "(", ",", ":", "public", "protected", "static",
                "required", "const", "is", "final", "c_array", "c_array_inout",
                "c_array_out"}:
            continue
        if i + 1 == len(words) or words[i + 1] not in {
                "=", ";", ",", ")", "}", "in", ":", "when", "if", "dependsOn"}:
            continue
        edits[tokens[start].start()] = ROLE[role] + " "
        if role != "w" or words[i + 1] != "=" or i + 2 >= len(words):
            continue
        j = i + 2
        while j + 2 < len(words) and words[j + 1] in (".", "?."):
            j += 2
        rhs = NAME.fullmatch(words[j])
        if (rhs and rhs[2] in ("s", "e") and j + 1 < len(words)
                and words[j + 1] == ";" and words[start] != "NativeBuffer"):
            edits[tokens[i + 2].start()] = "&"
            review.append((tokens[i + 2].start(), "verify projection eligibility"))
    pieces, last = [], 0
    for offset, insert in sorted(edits.items()):
        pieces.extend([source[last:offset], insert])
        last = offset
    pieces.append(source[last:])
    return "".join(pieces), {
        "insertions": sorted(edits.items()), "review": review,
        "legacy_names": sorted({word for word in words if NAME.fullmatch(word)}),
        "possible_collisions": {k: sorted(v) for k, v in names.items() if len(v) > 1}}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--stage", type=Path, help="new directory for preview copies and report")
    mode.add_argument("--check", action="store_true",
                      help="audit tracked source identifiers, including plain values and lone prefixes")
    args = parser.parse_args()
    if args.stage:
        args.stage.mkdir(parents=True, exist_ok=False)
    files = subprocess.check_output(["git", "ls-files", "-z", "--", "*.meo"], cwd=ROOT)
    report = {}
    for rel in files.decode().split("\0"):
        if not rel:
            continue
        raw = (ROOT / rel).read_bytes()
        source = raw.decode("utf8")
        proposed, row = preview(source)
        if args.check and row["legacy_names"]:
            print(f"{rel}: review {', '.join(row['legacy_names'])}")
        row["sha256"] = hashlib.sha256(raw).hexdigest()
        report[rel] = row
        if args.stage:
            target = args.stage / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(proposed.encode("utf8"))
    if args.stage:
        (args.stage / "preview.json").write_text(json.dumps(report, indent=2), encoding="utf8")
    print(len(report), "sources,", sum(len(r["insertions"]) for r in report.values()),
          "suggestions,", sum(bool(r["possible_collisions"]) for r in report.values()),
          "files with possible collisions")
    if args.check and any(row["legacy_names"] for row in report.values()):
        raise SystemExit("Review legacy spellings in repository sources. Names alone do not establish ownership.")


if __name__ == "__main__":
    main()
