"""Sequential installed author compatibility checks using the inventory commands."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[2]
CASES = """constants package-generation records event-queues event-registrations
generated-events generated-resources call-plans fixed-fields deferred replies sync
scalar-replies ordered-replies advanced-replies reply-text practical delivery bundle""".split()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("cases", nargs="*")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    author = compiler.with_name("meo-bind" + compiler.suffix)
    work = args.output.resolve()
    work.mkdir(parents=True, exist_ok=True)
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
        with log.open("wb") as out:
            result = subprocess.run(cmd, cwd=ROOT, env=dict(os.environ, MEO_TEST_AUTHOR=str(author)),
                                    stdout=out, stderr=subprocess.STDOUT)
        text = log.read_text(errors="replace")
        skips = [line for line in text.splitlines() if line.startswith("SKIP")]
        for line in skips:
            print(line, flush=True)
        # The installed workflow separately exercises this case on its fresh
        # LVGL package, comparing against the pinned 15.11 pixels.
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
