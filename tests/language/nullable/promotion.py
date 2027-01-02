"""Nullable values, presence proofs, diagnostics and cleanup in CLI projects."""
from pathlib import Path
import sys

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
from collections import Counter
import json
import re
import tempfile

from tests.support.project import invoke
from tests.support.allocations import audit_allocations, audit_compiler_cleanup
from tests.support.rollback import PublishedProject

FIXTURE = Path(__file__).with_suffix(".json")
PREFIX = "module sample;\nimport std.console { print };\n"
GOOD = 'void main() { print(17); }\n'
QUICK = {1, 9, 16, 24, 33, 58}


def projects(root, compiler, rows, baseline):
    invoke(root, compiler, "create", "cli", "sample")
    app = root / "sample"
    src = app / "src/sample/main.meo"

    def publish(program, output):
        return PublishedProject.publish(app, compiler, src, PREFIX + program, output)

    prior = publish(GOOD, "17")
    for row in rows:
        n = row["id"]
        if baseline:
            if row["baseline"] == "000":
                continue
            src.write_text(PREFIX + row.get("baselineSource", row["source"]), encoding="utf8")
            for code, cmd in zip(row["baseline"], (("check",), ("build",), ("build", "--debug"))):
                invoke(app, compiler, *cmd, status=int(code))
        elif "error" in row:
            src.write_text(PREFIX + row["source"], encoding="utf8")
            prior.reject(n, row["error"], row["line"])
            if n in (1, 9, 24, 38, 41, 65):
                raw = root / "single.meo"
                raw.write_text("\n" + PREFIX.split("\n", 1)[1] + row["source"], encoding="utf8")
                first = None
                for cmd in (("check", raw), ("--emit-c", raw, root / "bad.c")):
                    result = invoke(root, compiler, *cmd, status=1)
                    match = re.search(r"single\.meo:\d+:[^\n]*", result.stderr)
                    if (not match or row["error"] not in match[0] or
                            (first and first != match[0]) or (root / "bad.c").exists()):
                        raise RuntimeError((n, first, result))
                    first = match[0]
    prior.verify("17")
    for row in rows:
        if "output" in row and (not baseline or row["baseline"] == "000"):
            source = row.get("baselineSource", row["source"]) if baseline else row["source"]
            publish(source, row["output"])
    if not baseline and len(rows) > len(QUICK):
        # Imported finals and signatures must preserve guarded lookup diagnostics.
        pkg = root / "options"
        (pkg / "src/options").mkdir(parents=True)
        (pkg / "meo.toml").write_text('[package]\nname="options"\nkind="library"\n', encoding="utf8")
        (pkg / "src/options/values.meo").write_text(
            "module options; public final int64 key = 5; "
            "public int64 get() { return key; }", encoding="utf8")
        with (app / "meo.toml").open("a", encoding="utf8") as manifest:
            manifest.write('\n[dependencies]\noptions={path="../options"}\n')
        imported = ("import options as opt;\nfinal bool emptyValue = opt.key == 5;\n"
                    "void main() { own Map<int64,int64> values = new Map<int64,int64>(); int64 nValue = values[opt.get()] ?? 7; print(emptyValue); print(nValue); }")
        prior = publish(imported, "true\n7")
        src.write_text(PREFIX + imported.replace(" ?? 7", ""), encoding="utf8")
        prior.reject("imported", "expected non-null int64", 5)
        prior.verify("true\n7")
        publish(imported, "true\n7")
    publish(GOOD, "17")
    print("PASS Phase 33 projects", len(rows), flush=True)


def audit(root, compiler, rows):
    failures = []
    for row in rows:
        path = root / f"case{row['id']}.meo"
        path.write_text(PREFIX.split("\n", 1)[1] + row["source"], encoding="utf8")
        if "error" in row:
            failures.append(path)
        if row["id"] in (58, 78, 82):
            good = path
            audit_allocations(root, compiler, good, row["output"])
    audit_compiler_cleanup(root, compiler, good, *failures)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=("quick", "projects", "allocations", "baseline"))
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    rows = json.loads(FIXTURE.read_text(encoding="utf8"))
    assert [r["id"] for r in rows] == list(range(1, len(rows) + 1))
    assert Counter(r["baseline"] for r in rows[:66]) == {"000": 24, "011": 21, "111": 21}
    assert all(("error" in r) != ("output" in r) for r in rows)
    with tempfile.TemporaryDirectory(prefix="phase33-") as folder:
        root = Path(folder)
        if args.only == "quick":
            rows = [r for r in rows if r["id"] in QUICK]
        if args.only == "baseline":
            rows = rows[:66]
        if args.only != "allocations":
            projects(root, compiler, rows, args.only == "baseline")
        if args.only in (None, "allocations"):
            audit(root, compiler, rows)
