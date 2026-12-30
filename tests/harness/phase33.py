"""Nullable values, presence proofs, diagnostics and cleanup in CLI projects."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import tempfile

from phase28c import invoke
from phase29 import audit_allocations, audit_compiler_cleanup
from phase30_rollback import PublishedProject

FIXTURE = Path(__file__).resolve().parents[1] / "fixtures/phase33.json"
PREFIX = "module sample;\nimport std.console { print };\n"
GOOD = 'void main() { print(17); }\n'
QUICK = {1, 9, 16, 24, 33, 58}


def projects(root, compiler, rows, baseline):
    invoke(root, compiler, "create", "cli", "sample")
    app = root / "sample"
    src = app / "src/sample/main.meo"
    exe = app / "build" / ("sample" + compiler.suffix)

    def publish(program, output):
        src.write_text(PREFIX + program, encoding="utf8")
        invoke(app, compiler, "check")
        invoke(app, compiler, "build")
        invoke(app, compiler, "build", "--debug")
        result = invoke(app, compiler, "run")
        if result.stdout.strip() != output:
            raise RuntimeError((program, output, result))
        published = PublishedProject(app, compiler, exe)
        published.verify(output)
        return published

    prior = publish(GOOD, "17")
    for row in rows:
        n = row["id"]
        if baseline:
            if row["baseline"] == "000":
                continue
            src.write_text(PREFIX + row["source"], encoding="utf8")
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
            publish(row["source"], row["output"])
    if not baseline and len(rows) > len(QUICK):
        # Imported module finals and signatures must retain nullable storage.
        pkg = root / "options"
        (pkg / "src/options").mkdir(parents=True)
        (pkg / "meo.toml").write_text('[package]\nname="options"\nkind="library"\n', encoding="utf8")
        (pkg / "src/options/values.meo").write_text(
            "module options; public final int64? v_none = null; "
            "public int64? get() { return v_none; }", encoding="utf8")
        with (app / "meo.toml").open("a", encoding="utf8") as manifest:
            manifest.write('\n[dependencies]\noptions={path="../options"}\n')
        imported = ("import options as opt;\nfinal bool v_empty = null == opt.v_none;\n"
                    "void main() { int64 v_n = opt.get() ?? 7; print(v_empty); print(v_n); }")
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
