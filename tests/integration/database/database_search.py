"""Phase 26.1 file-search integration and bounded lifetime checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import subprocess
import tempfile
from types import SimpleNamespace

from tests.interop.bindings.native_author_tests import require
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.stdlib.regex.regex_tests import ROOT, invoke

SOURCE = ROOT / "examples/regex_search/src/regex_search/main.meo"
QUERY = ("--json", "--suffix", ".txt", "regex", "tea[0-9]+", "my files")
EXPECTED = {"files": 3, "matches": [
    {"path": "a.txt", "start": 2, "end": 7},
    {"path": "sub/雪 day.txt", "start": 0, "end": 4},
    {"path": "sub/雪 day.txt", "start": 5, "end": 9},
]}


def project(compiler, root):
    invoke(root, compiler, "create", "cli", "regex_search")
    app = root / "regex_search"
    (app / "src/regex_search/main.meo").write_bytes(SOURCE.read_bytes())
    tree = app / "my files"
    (tree / "sub/empty").mkdir(parents=True)
    (tree / "a.txt").write_bytes("🙂 tea42".encode())
    (tree / "sub/雪 day.txt").write_bytes(b"tea7\ntea8")
    (tree / "sub/other.bin").write_bytes(b"\xff")
    (tree / "z.txt").write_bytes(b"--help")
    (app / "bad").mkdir()
    (app / "bad/first").write_bytes(b"tea")
    (app / "bad/last").write_bytes(b"tea" * 65)
    invoke(app, compiler, "build")
    require(json.loads(invoke(app, compiler, "run", "--", *QUERY)) == EXPECTED, "CLI JSON")
    require(invoke(app, compiler, "run", "--", "--timeout-ms", "0", *QUERY,
                   status=124, error=b"timed out") == b"", "partial timeout output")
    invoke(app, compiler, "build", "--debug")
    exe = app / "build" / ("regex_search" + compiler.suffix)
    for binary in (exe, exe.parent / "debug" / exe.name):
        p = subprocess.run([binary, "--time", *QUERY], cwd=app, timeout=25, capture_output=True)
        require(p.returncode == 0 and json.loads(p.stdout) == EXPECTED and
                re.fullmatch(rb"elapsed_ms=\d+\r?\n", p.stderr), p)
        require(invoke(app, binary, "--suffix=.txt", "literal", "tea", tree.name) ==
                "a.txt\t2 5\nsub/雪 day.txt\t0 3\nsub/雪 day.txt\t5 8\n".encode(), "tree order")
        require(invoke(app, binary, "literal", "--help", "my files/z.txt") == b"0 6\n", "dash query")
        require(invoke(app, binary, "regex", "tea[0-9]+", "my files/a.txt") == b"2 7\n", "legacy span")
        require(json.loads(invoke(app, binary, "-j", "literal", "x", "my files/sub/empty")) ==
                {"files": 0, "matches": []}, "empty tree")
        require(b"--timeout-ms" in invoke(app, binary, "--help"), "help")
        require(json.loads(invoke(app, binary, "-j", "literal", "--", "--help", "my files/z.txt")) ==
                {"files": 1, "matches": [{"path": "my files/z.txt", "start": 0, "end": 6}]}, "end options")
        for args, error in [
            (("--json", "literal", "tea", tree.name), b"other.bin"),
            (("--json", "regex", "tea", "bad"), b"bad/last"),
            (("literal", "tea", "bad"), b"search limit"),
            (("regex", "(", "my files/sub/empty"), b"pattern error"),
            (("--json", "-j", "literal", "tea", tree.name), b"repeated"),
            (("--timeout-ms=-1", *QUERY), b"nonnegative"),
            (("--timeout-ms=abc", *QUERY), b"nonnegative"),
            (("--suffix", ".txt", "regex", "tea", "my files/a.txt"), b"directory"),
        ]:
            require(not invoke(app, binary, *args, status=2, error=error), args)
    limit = app / "limit.txt"
    limit.write_bytes(b"a" * 65533 + b"tea")
    require(invoke(app, exe, "literal", "tea", limit.name) == b"65533 65536\n", "exact file limit")
    limit.write_bytes(limit.read_bytes() + b"!")
    require(not invoke(app, exe, "literal", "tea", limit.name, status=2, error=b"limit.txt"), "file limit")
    hits = app / "hits"
    hits.mkdir()
    for n in range(64):
        (hits / str(n)).write_bytes(b"x" * 64)
    require(len(invoke(app, exe, "literal", "x", "hits").splitlines()) == 4096, "exact match limits")
    (hits / "extra").write_bytes(b"x")
    require(not invoke(app, exe, "--json", "literal", "x", "hits", status=2, error=b"total matches"),
            "partial output after aggregate overflow")
    # Reject aliases even if a suffix would have excluded the offending file.
    links = app / "links"
    links.mkdir()
    os.link(tree / "a.txt", links / "alias")
    try:
        require(not invoke(app, exe, "--suffix=.txt", "literal", "tea", "links",
                           status=2, error=b"alias"), "hard link")
    finally:
        (links / "alias").unlink()
    if os.name != "nt":
        (links / "loop").symlink_to(".", target_is_directory=True)
        require(not invoke(app, exe, "regex", "tea", "links", status=2, error=b"loop"), "symlink")
    print("PASS CLI, debug/release, Unicode, traversal, filtering, JSON, timing and rejection", flush=True)
    return app


def ledger(compiler, root, app, exhaustive=False):
    invoke(root, compiler, "--emit-c", SOURCE, root / "program.c")
    # The 4,096-hit rejection case needs the ledger's 32,768-slot profile.
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "tracked",
        ROOT / "tests/memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", os.name != "nt",
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS", "-DMEO_AST_PROFILE",
        "-DISOLATE_PROBE", "-DPROCESS_ARGUMENT_PROBE", "-DMEO_AUTHOR_PROBE", "-DMEO_TEST_INTERRUPT",
        "-DMEO_REPORT_DENIAL")
    env.pop("MEO_DENY", None)
    env.pop("MEO_REPEAT", None)

    def run(args, step="work", **settings):
        flags = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" and step == "before" else 0
        p = subprocess.run([probe, *args], cwd=app, env=dict(env, BIND_STEP=step, **settings),
                           creationflags=flags, capture_output=True, timeout=30)
        require(re.search(rb"^peak \d+ final 0\r?$", p.stderr, re.M) and
                not re.search(rb"Sanitizer|runtime error:|runtime invariant failed|cleanup failed", p.stderr), p)
        return p

    good = run(QUERY)
    require(good.returncode == 0 and json.loads(good.stdout) == EXPECTED, good)
    count = int(re.search(rb"allocation attempts (\d+)", good.stderr)[1])
    peak = int(re.search(rb"peak (\d+) final 0", good.stderr)[1])
    for args, status, message in [
        (("literal", "tea", "bad"), 2, b"search limit"),
        (("literal", "tea", "absent"), 2, b"file error"),
        (("literal", "x", "hits"), 2, b"total matches"),
        (("regex", "(", "bad"), 2, b"pattern error"),
        (("literal", "tea", "my files"), 2, b"other.bin"),
        (("--timeout-ms=0", *QUERY), 124, b"timed out"),
    ]:
        p = run(args)
        require(p.returncode == status and not p.stdout and message in p.stderr, p)
    # The existing signal hook fires on the second checkpoint, after matching
    # this single file but before any staged spans are published.
    interrupted = run(("literal", "tea", "my files/a.txt"), step="before")
    require(interrupted.returncode == 130 and not interrupted.stdout and
            b"search interrupted" in interrupted.stderr, interrupted)
    print(f"PASS signal and timeout cleanup, peak={peak} bytes, final=0", flush=True)
    # Sample early, middle and final allocations in the complete directory run.
    sites = sorted({1, 2, count - 1, count, *(count * i // 16 for i in range(1, 16))})
    if exhaustive:
        sites = range(1, count + 1)
    print(f"Checking {len(sites)} of {count} allocation positions", flush=True)
    for site in sites:
        for mode in ("once", "repeat"):
            p = run(QUERY, MEO_DENY=str(site), MEO_REPEAT=mode)
            require(f"denied allocation {site}".encode() in p.stderr.splitlines() and
                    p.returncode in (1, 2) and not p.stdout, (site, mode, p))
    retry = run(QUERY)
    require(retry.returncode == 0 and json.loads(retry.stdout) == EXPECTED, retry)
    print(f"PASS {len(sites) * 2} allocation failures, zero live bytes and retry", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--exhaustive", action="store_true", help="opt in to both denials at every observed position")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="Meo search ") as tmp:
        root = Path(tmp).resolve()
        app = project(compiler, root)
        ledger(compiler, root, app, args.exhaustive)
