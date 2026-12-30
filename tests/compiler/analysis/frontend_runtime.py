#!/usr/bin/env python3
"""Regeneration and emission checks for readable compiler runtime sources."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import hashlib
import json
import subprocess
import sys


ROOT = TESTS.parent
RUNTIME = ROOT / "runtime"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path)
    parser.add_argument("--save", type=Path, required=True)
    args = parser.parse_args()
    args.save.mkdir(parents=True)
    check = subprocess.run(
        [sys.executable, "-B", str(ROOT / "scripts" / "embed_runtime.py"), "--check"],
        cwd=ROOT, capture_output=True, text=True,
    )
    if check.returncode:
        raise RuntimeError(check.stdout + check.stderr)
    fragments = sorted(RUNTIME.rglob("*.inc"))
    headers = sorted(p for p in RUNTIME.rglob("*.h")
                     if p.name not in {"socket_pilot.h", "string_sink_runtime.h"})
    expected = {p.parent.with_suffix(".h") for p in fragments}
    if not fragments or expected != set(headers):
        raise RuntimeError(f"unexpected runtime inventory: {len(fragments)} fragments, {len(headers)} headers")
    observations = []
    if args.compiler:
        for name in ("phase96_scalar", "static_atomic", "suspend_proofs", "suspension_cleanup"):
            work = args.save / name
            work.mkdir()
            source = input_path((name + ".meo"))
            output = work / "program.c"
            run = subprocess.run([str(args.compiler.resolve()), "--emit-c", str(source), str(output)],
                                 cwd=ROOT, capture_output=True, text=True)
            if run.returncode:
                raise RuntimeError(run.stdout + run.stderr)
            observations.append({
                "name": name,
                "bytes": output.stat().st_size,
                "sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
            })
    (args.save / "phase11_runtime.json").write_text(
        json.dumps({"headers": len(headers), "fragments": len(fragments), "emissions": observations},
                   indent=2) + "\n", encoding="utf-8",
    )
    print(f"PASS {len(fragments)} readable runtime fragments generate {len(headers)} headers", flush=True)


if __name__ == "__main__":
    main()
