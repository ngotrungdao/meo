"""Sequential installed author compatibility checks using the inventory commands."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import subprocess
import sys
import time

ROOT = TESTS.parent
CASES = """constants package-generation records event-queues event-registrations
generated-events generated-resources call-plans fixed-fields deferred replies sync
scalar-replies ordered-replies advanced-replies reply-text practical delivery bundle""".split()


def tracked_author(compiler, work, *, validate=True):
    from types import SimpleNamespace
    from tests.interop.author.bind_candidate import flat_source, run, compile_probe
    (work/"author.meo").write_bytes(flat_source().encode())
    run(compiler, "--emit-c", "author.meo", "program.c", cwd=work)
    mode = ["-DMEO_RUNTIME_VALIDATE"] if validate else []
    name = "tracked" if validate else "tracked_release"
    author, _ = compile_probe(SimpleNamespace(compiler=compiler, root=work), name,
        ROOT/"tests/memory/allocations/providers/allocation_probe.c", compiler.parent/"stdlib", False,
        *mode,"-DMEO_REPORT_LIVE_BYTES","-DMEO_COUNT_ATTEMPTS",
        "-O1","-DMEO_AUTHOR_MATRIX","-DMEO_AST_PROFILE","-DMEO_TRACK_REALLOC","-DPROCESS_ARGUMENT_PROBE","-DMEO_AUTHOR_PROBE")
    return author


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--reference", type=Path, help="select a specific C++ reference binary")
    parser.add_argument("--build-probe", action="store_true", help="instrument the current Meo source for this matrix")
    parser.add_argument("--tracked-author", type=Path, help="Meo author built with allocation_probe.c")
    parser.add_argument("cases", nargs="*")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    author = compiler.with_name("meo-bind" + compiler.suffix)
    if args.reference:
        if args.build_probe or args.tracked_author:
            parser.error("choose a reference or a Meo probe")
        author = args.reference.resolve(strict=True)
    if args.tracked_author:
        author = args.tracked_author.resolve(strict=True)
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=True)
    if args.build_probe or (not args.reference and not args.tracked_author):
        if args.tracked_author:
            parser.error("select one probe source")
        author = tracked_author(compiler, work, validate=args.build_probe)
        args.tracked_author = author
    inventory = json.loads((ROOT / "tests/test_inventory.json").read_bytes())
    commands = {row["id"]: row["command"] for row in inventory["entries"]}
    failed = []
    for case in args.cases or CASES:
        if case not in CASES:
            parser.error(case)
        cmd = [v.format(python=sys.executable, compiler=compiler, dist=args.inputs.resolve(), scratch=work)
               for v in commands["native-" + case]]
        start = time.monotonic()
        log = work / (case + ".log")
        marker = work / (case + ".selected")
        marker.unlink(missing_ok=True)
        with log.open("wb") as out:
            result = subprocess.run(cmd, cwd=ROOT, env=dict(os.environ, MEO_TEST_AUTHOR=str(author),
                                    MEO_TEST_LEDGER="probe" if args.tracked_author else "reference",
                                    MEO_TEST_SELECTION=str(marker)),
                                    stdout=out, stderr=subprocess.STDOUT)
        text = log.read_text(errors="replace")
        skips = [line for line in text.splitlines() if line.startswith("SKIP")]
        for line in skips:
            print(line, flush=True)
        # The installed workflow separately exercises this case on its fresh
        # LVGL package, comparing against the pinned 15.11 pixels.
        if not marker.exists() or marker.read_text(encoding="utf8") != str(author):
            failed.append(case)
            print("FAIL", case, "author selection unconfirmed", text[-400:], flush=True)
            break
        if result.returncode or any(not line.startswith("SKIP optional LVGL burst") for line in skips):
            failed.append(case)
            print("FAIL", case, text[-700:], flush=True)
            if "alarm" in text.lower() or "missing cleanup evidence" in text:
                break
        else:
            print("PASS", case, round(time.monotonic()-start, 2), flush=True)
    if failed:
        sys.exit("failed: " + ", ".join(failed))


if __name__ == "__main__":
    main()
