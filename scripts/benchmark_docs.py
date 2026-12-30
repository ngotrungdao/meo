"""Instrument handbook retrieval for independent navigation reviews."""
import fnmatch
import hashlib
import json
from pathlib import Path
import re
import sys

FIX = Path("tests/documentation/navigation")
OUT = Path("dist/navigation36")


def corpus():
    return {p.as_posix(): p.read_text(encoding="utf8")
            for p in [Path("AGENTS.md"), Path("README.md"), *sorted(Path("docs").rglob("*.md"))]}


def search(name, requests):
    OUT.mkdir(parents=True, exist_ok=True)
    files = corpus()
    hashes = "".join(f"{hashlib.sha256(text.encode()).hexdigest()}  {path}\n"
                     for path, text in files.items())
    manifest = OUT / (name + ".sha256")
    if manifest.exists() and manifest.read_text() != hashes:
        raise SystemExit("Handbook changed during evaluation")
    manifest.write_text(hashes)
    paths = {path: text.splitlines() for path, text in files.items()}
    for request in requests:
        ids, glob, pattern, *options = request.split(";")
        radius = int(options[0]) if options else 0
        limit = int(options[1]) if len(options) > 1 else 35
        ranges = [r.split("-") for r in pattern[1:].split(",")] if pattern.startswith("@") else []
        seen, output, hits = {}, [], 0
        for path, lines in paths.items():
            if not fnmatch.fnmatchcase(path, glob):
                continue
            for i, line in enumerate(lines):
                match = (any(int(r[0]) <= i+1 <= int(r[-1]) for r in ranges)
                         if ranges else re.search(pattern, line, re.I))
                if not match:
                    continue
                hits += 1
                if hits > limit:
                    continue
                if path not in seen:
                    seen[path] = []
                    output.append(path)
                for j in range(max(0, i-radius), min(i+radius+1, len(lines))):
                    if j+1 not in seen[path]:
                        seen[path].append(j+1)
                        output.append(f"{j+1} {lines[j]}")
        result = "\n".join([f"{ids} {hits} hits", *output])
        print(result)
        with (OUT / (name + ".jsonl")).open("a", encoding="utf8") as log:
            log.write(json.dumps(dict(query=request, hits=hits, lines=seen, chars=len(result))) + "\n")


def rows(path, count, columns, separator="\t"):
    result = {}
    for line in path.read_text(encoding="utf8").splitlines():
        fields = line.split(separator, 1 if separator == ". " else -1)
        if (len(fields) != columns or not all(fields) or
                fields[0] != str(len(result) + 1)):
            raise ValueError(f"bad row in {path}: {line}")
        result[int(fields[0])] = fields[1:]
    if len(result) != count:
        raise ValueError(f"{path}: expected {count} rows")
    return result


def references(text):
    for ref in text.split():
        path, intervals = ref.split(":")
        lines = set()
        for interval in intervals.split(","):
            parts = interval.split("-")
            start, end = int(parts[0]), int(parts[-1])
            if not 1 <= start <= end:
                raise ValueError(ref)
            lines.update(range(start, end + 1))
        yield (path if path.startswith("docs/") or path == "AGENTS.md" else "docs/" + path), lines


def report(name, directory, verbose=True):
    from statistics import median
    count = 10 if name == "variants" else 50
    answers = rows(directory / (name + ".tsv"), count, 4)
    primary = rows(FIX / ("variants-rubric.tsv" if count == 10 else "rubric.tsv"), count, 3)
    log = [json.loads(line) for line in (directory / (name + ".jsonl")).read_text(
        encoding="utf8").splitlines()]
    manifest = {line[66:]: line[:64] for line in
                (directory / (name + ".sha256")).read_text(encoding="utf8").splitlines()}
    files = corpus()
    seen = set()
    queries = {i: [] for i in range(count+1)}
    for entry in log:
        for tag in entry["query"].split(";")[0].split(","):
            queries[int(tag)].append(entry["lines"])
        for path, numbers in entry["lines"].items():
            if path not in manifest or min(numbers) < 1:
                raise ValueError(path)
            seen.update((path, n) for n in numbers)
    first_page, first_passage, found, locations = 0, 0, 0, 0
    stats, missed, long, unsupported = [], [], [], []
    for i, (_, citations, _) in answers.items():
        refs = list(references(citations))
        locations += len(refs)
        pages = {path for path, _ in refs}
        accessed = {path for query in queries[i] for path in query}
        first = queries[i][0] if queries[i] else {}
        first_page += bool(pages.intersection(first))
        hit = any(lines.intersection(first.get(path, [])) for path, lines in refs)
        first_passage += hit
        destination = "docs/" + primary[i][0]
        if destination not in manifest:
            raise ValueError(f"{i}: missing primary page {destination}")
        found += destination in accessed
        if not hit:
            missed.append(i)
        if len(queries[i]) > 5:
            long.append(i)
        stats.append((len(queries[i]), len(accessed), len(pages)))
        for path, lines in refs:
            if path not in manifest or path not in files:
                raise ValueError(f"{i}: missing {path}")
            text = files[path]
            if (hashlib.sha256(text.encode()).hexdigest() == manifest[path]
                    and max(lines) > len(text.splitlines())):
                raise ValueError(f"{i}: invalid citation {path}")
            if not any((path, n) in seen for n in lines):
                unsupported.append((i, path))
    if verbose:
        print(name, "answers", count, "citations", locations, "first page", first_page,
              "first passage", first_passage, "primary", found)
        print("queries", len(log), "orientation", len(queries[0]), "empty",
              sum(not r["hits"] for r in log), "characters", sum(r["chars"] for r in log),
              "distinct handbook lines", sum(p.startswith("docs/") for p, _ in seen),
              "medians", list(map(median, zip(*stats))))
        print("first passage misses", missed, "over five queries", long,
              "citations without retrieval overlap", unsupported)


def check():
    rows(FIX / "questions.txt", 50, 2, ". ")
    rows(FIX / "variants.txt", 10, 2, ". ")
    for name in ("baseline", "questions", "variants"):
        report(name, FIX, False)
    if (FIX / "questions.sha256").read_bytes() != (FIX / "variants.sha256").read_bytes():
        raise ValueError("Readers used different handbooks")
    print("PASS navigation fixtures")



if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    if sys.argv[1:] == ["check"]:
        check()
    elif sys.argv[1:2] == ["report"] and sys.argv[2:] in (["questions"], ["variants"], ["baseline"]):
        name = sys.argv[2]
        report(name, OUT if (OUT / (name + ".tsv")).exists() else FIX)
    elif sys.argv[1:2] and sys.argv[1] in ("questions", "variants"):
        search(sys.argv[1], sys.argv[2:])
    else:
        raise SystemExit("Use check, report SET or SET QUERY ...")
