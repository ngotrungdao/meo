"""Compare immediate native replies and a Meo-controlled pull loop on offline SQLite."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.interop.bindings.native_author_tests import HANDLE, TEXT, VALUE, binding, require
from tests.interop.projects.native_desktop import consumer
from tests.interop.bindings.native_generation_tests import ROOT, SQLITE_SHA3, put, run, sqlite_project

FIXTURE = ROOT / "tests/interop/replies/replies1510"

from tests.support.test_support import build_windows_executable

EXPECTED = ["2357", "2357", "1", "2", "235"]


def exercise(compiler, root, archive):
    p, functions = sqlite_project(compiler, root, archive, (FIXTURE / "api.meo").read_text())
    for name in ("replies.h", "replies.c"):
        shutil.copyfile(FIXTURE / name, p.pkg / name)
    p.entry = "database/replies.h"
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('units=["bindings.c"', 'units=["bindings.c","replies.c"'))
    visit = binding(VALUE, HANDLE, TEXT, VALUE, dict(kind="output", nullable=False, commit="zero"),
                    errors="nonzero")
    visit["call"]["blocking"] = "may-block"
    functions["visit_rows"] = visit
    # Both headers are public. Keep the pinned vendor source intact.
    report = p.inspect(functions, "--public-root", p.module)
    p.review(functions)
    image, rows = p.generate()
    require(rows["visit_rows"]["outcome"] == "generated adapter" and
            rows["sqlite3_step"]["outcome"] == "direct binding", rows)
    main = (FIXTURE / "main.meo").read_text()
    app, lines = consumer(p, image, main, str.splitlines)
    require(lines == EXPECTED, lines)
    run(compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + compiler.suffix)
    require(run(debug, cwd=app).splitlines() == EXPECTED, "debug reply mismatch")
    print("PASS", report["target"], "native continue/abort, bounded snapshot, overflow, NULL,",
          "pull to completion, throw, cancel and early stop", lines, flush=True)
    return p, image, report["target"]


def probe(p, image, sanitize):
    root, compiler = p.root, p.compiler
    src = image / "src/database"
    declarations = (src / "bindings.meo").read_text().split("\n", 1)[1]
    api = (src / "api.meo").read_text().split("\n", 1)[1].replace("public ", "")
    main = (FIXTURE / "main.meo").read_text().split("import database as api;", 1)[1].replace("api.", "")
    put(root / "sample.meo", "import std.console { print };\n" + declarations + api + main)
    run(compiler, "--emit-c", "--c-header", image / "bindings.h", root / "sample.meo", root / "program.c",
        cwd=root)
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
             "-DMEO_ALLOCATION_PROBE_ENTRY=reply_main", "-DMEO_WORKERS=1", "-DISOLATE_PROBE"]
    env = dict(os.environ)
    if sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
    units = [FIXTURE.parent / "allocation_probe.c", image / "bindings.c",
             image / "replies.c", FIXTURE / "account.c"]
    includes = [root, image, p.pkg]
    exe = root / ("check" + compiler.suffix)
    if os.name == "nt":
        build_windows_executable(compiler, exe, units, root, includes, flags)
    else:
        run("/usr/bin/clang", "-std=c99", *flags, *(x for path in includes for x in ("-I", path)), *units,
            "-o", exe, "-pthread", "-lm", "-ldl", cwd=root)

    def execute(*args, failed=False):
        result = subprocess.run([exe, *args], cwd=root, env=env, capture_output=True, text=True, timeout=25)
        err = result.stderr
        peak = re.search(r"^peak (\d+) final 0$", err, re.M)
        balance = re.search(r"^databases=(\d+) statements=(\d+) steps=(\d+) sqlite_live=0$", err, re.M)
        require(result.returncode == int(failed) and peak and balance and "Sanitizer" not in err and
                "MEO still waiting" not in err and "unobserved" not in err,
                (args, result.returncode, result.stdout, err[:1200]))
        if failed:
            require(re.search(r"^MEO .*(failed|OutOfMemoryException)", err, re.M), (args, err))
        return result, int(peak[1]), tuple(map(int, balance.groups()))

    result, peak, counts = execute("count")
    # 4 rows + DONE, throw on row 1, cancel on row 1, stop on row 3.
    require(result.stdout.splitlines() == EXPECTED and counts == (5, 4, 10), result)
    sites = int(re.search(r"allocation attempts ([1-9]\d*)", result.stderr)[1])
    for site in range(1, sites + 1):
        for mode in ("once", "repeat"):
            execute(str(site), mode, failed=True)
    metrics = dict(databases=counts[0], statements=counts[1], steps=counts[2], sites_per_mode=sites,
                   peak=peak, final=0, sqlite_live=0)
    print("PASS checked replies", metrics, flush=True)
    return metrics


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sqlite", type=Path, required=True)
    parser.add_argument("--if-available", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if args.sanitize and os.name == "nt":
        parser.error("sanitizers require POSIX Clang")
    if args.if_available and not args.sqlite.exists():
        print("SKIP optional pinned SQLite amalgamation")
        sys.exit(0)
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo replies ") as folder:
        project, package, target = exercise(args.compiler.resolve(strict=True), Path(folder).resolve(), args.sqlite)
        metrics = probe(project, package, args.sanitize)
        if args.report:
            data = dict(target=target, amalgamation_sha3_256=SQLITE_SHA3, output=EXPECTED, probe=metrics,
                        sanitized=args.sanitize, leak_detection=args.sanitize and sys.platform == "linux")
            put(args.report, json.dumps(data, sort_keys=True, indent=2) + "\n")
