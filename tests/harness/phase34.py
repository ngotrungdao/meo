"""Generic calls, static storage and collection arguments in CLI projects."""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import tempfile

from phase28c import invoke
from phase29 import audit_allocations, audit_compiler_cleanup
from phase30_rollback import PublishedProject

FIXTURE = Path(__file__).resolve().parents[1] / "fixtures/phase34.json"
PREFIX = "module sample;\nimport std.console { print };\n"
GOOD = 'void main() { print(17); }\n'
QUICK = {1, 17, 50, 77, 91, 98}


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
            if n in (1, 11, 20, 50, 79, 91, 98):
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
        runtime = row.get("baseline_runtime" if baseline else "runtime")
        if runtime:
            src.write_text(PREFIX + row["source"], encoding="utf8")
            invoke(app, compiler, "check")
            for flags, path in zip(((), ("--debug",)), prior.images):
                invoke(app, compiler, "build", *flags)
                result = invoke(app, path, status=1)
                if runtime not in result.stderr:
                    raise RuntimeError((row["id"], result))
    publish(GOOD, "17")
    if not baseline and len(rows) > len(QUICK):
        editor(app, compiler, src)
        pkg = root / "store"
        invoke(root, compiler, "create", "lib", "store")
        library = pkg / "src/store/main.meo"
        library.write_text("module store; public class Cache<T : value> { "
                           "static List<T> s_items = new List<T>(); "
                           "static void put(T v_x) { Cache<T>.s_items.add(v_x); } }",
                           encoding="utf8")
        with (app / "meo.toml").open("a", encoding="utf8") as manifest:
            manifest.write('\n[dependencies]\nstore={path="../store"}\n')
        program = ('import store as st;\nvoid main() { st.Cache<int64>.put(7); '
                   'print(st.Cache<int64>.s_items[0]); }')
        prior = publish(program, "7")
        src.write_text(PREFIX + program.replace("put(7)", 's_items.add("bad")'), encoding="utf8")
        prior.reject("imported", "expected int64, got string", 4)
        prior.verify("7")
        publish(program, "7")
        library_rollback(pkg, compiler, library)
    print("PASS Phase 34 projects", len(rows), flush=True)


def library_rollback(pkg, compiler, src):
    from native_project_tests import published
    valid = ('module store;\nexport "C" int64 countItems() { '
             'List<int64> s_list=new List<int64>(); s_list.add(1); return s_list.count(); }')
    src.write_text(valid, encoding="utf8")
    invoke(pkg, compiler, "build")
    before = published(pkg)
    if not any(path.endswith((".dll", ".so", ".dylib")) for path in before):
        raise RuntimeError(before)
    src.write_text(valid.replace("add(1)", 'add("bad")'), encoding="utf8")
    result = invoke(pkg, compiler, "build", status=1)
    if "expected int64, got string" not in result.stderr or published(pkg) != before:
        raise RuntimeError(result)
    src.write_text(valid, encoding="utf8")
    invoke(pkg, compiler, "build")


def editor(app, compiler, src):
    from native_analysis_tests import _server, _edit, test_uri
    uri = test_uri(src)
    body = PREFIX + ('class Cache<T : value> { static List<T> s_items = new List<T>(); '
                     'static void put(T v_x) { Cache<T>.s_items.add(v_x); } }\n'
                     'void main() { Cache<int64>.put(1); }')
    with _server(compiler, app, None) as client:
        _edit(client, uri, 1, body)
        bad = body.replace("add(v_x)", 'add("bad")')
        _edit(client, uri, 2, bad, "list element: expected int64, got string", '"bad"')
        _edit(client, uri, 3, body)
        wrong = body.replace("put(1)", 's_items.add(null)')
        _edit(client, uri, 4, wrong, "list element: cannot assign null to int64", "null")
        _edit(client, uri, 5, body)


def audit(root, compiler, rows):
    failures = []
    for row in rows:
        path = root / f"case{row['id']}.meo"
        path.write_text(PREFIX.split("\n", 1)[1] + row["source"], encoding="utf8")
        if "error" in row:
            failures.append(path)
        if row["id"] in (77, 87, 130, 161):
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
    assert Counter(r["baseline"] for r in rows[:113]) == {"000": 42, "011": 35, "111": 36}
    assert all(len(r.keys() & {"error", "output", "runtime"}) == 1 for r in rows)
    with tempfile.TemporaryDirectory(prefix="phase34-") as folder:
        root = Path(folder)
        if args.only == "quick":
            rows = [r for r in rows if r["id"] in QUICK]
        if args.only == "baseline":
            rows = rows[:113]
        if args.only != "allocations":
            projects(root, compiler, rows, args.only == "baseline")
        if args.only in (None, "allocations"):
            audit(root, compiler, rows)
