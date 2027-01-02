"""Phase 22 installed value algorithms, bounded streams and utility verification."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import statistics
import subprocess
import tempfile
import time

from tests.stdlib.utilities.codec_profile import profile
from tests.stdlib.utilities.codec_tests import HERE, allocations, command, require

FIX = HERE / "stdlib/utilities/codec"


def projects(compiler, root):
    command(root, compiler, "create", "cli", "wavec")
    app = root / "wavec"
    main = app / "src/wavec/main.meo"
    exe = "wavec" + compiler.suffix

    def stage(name):
        text = (FIX / (name + "_c.meo")).read_text(encoding="utf-8-sig")
        if not text.startswith("module "):
            text = "module wavec;\n" + text
        main.write_bytes(text.encode())
        command(app, compiler, "build")

    stage("wave")
    require(command(app, compiler, "run") == b"wave-ok", "release")
    command(app, compiler, "build", "--debug")
    require(command(app, app / "build/debug" / exe) == b"wave-ok", "debug")
    print("PASS installed algorithms and buffering", flush=True)
    stage("pipe")
    require(command(app, compiler, "run", "--", app / "build" / exe) == b"pipe-ok", "pipe")
    print("PASS pipe echo", flush=True)
    stage("sock")  # Compile only. No connections.
    command(app, compiler, "check")
    valid = main.read_bytes()
    previous = (app / "build" / exe).read_bytes()
    main.write_bytes(valid.replace(b"connectAsync(hostValue, portValue, 1000)", b"connectAsync(hostValue)"))
    for action in ("check", "build"):
        rejected = subprocess.run([compiler, action], cwd=app, capture_output=True, timeout=60)
        require(rejected.returncode and b"connectAsync" in rejected.stderr and
                b"main.meo:7" in rejected.stderr and b"unknown callable" not in rejected.stderr, rejected)
        require((app / "build" / exe).read_bytes() == previous, "replaced executable")
    print("PASS compiled socket adapter, rejection and rollback", flush=True)
    stage("utility")
    lines = [f"{(i * 73) % 128:03d}-café" for i in range(128)]
    data = "\r\n".join(lines).encode()
    src = app / "input.txt"
    src.write_bytes(data)
    require(json.loads(command(app, compiler, "run")) == sorted(lines), "sorted output")
    samples = []
    for _ in range(5):
        start = time.perf_counter()
        result = command(app, app / "build" / exe)
        samples.append(time.perf_counter() - start)
        require(json.loads(result) == sorted(lines), result)
    print(f"PASS {len(data)} input bytes, median {len(data)/statistics.median(samples)/1024:.1f} KiB/s", flush=True)
    src.write_bytes(b"x" * 4097)
    p = subprocess.run([app / "build" / exe], cwd=app, capture_output=True, timeout=15)
    require(p.returncode and b"StreamError" in p.stderr and not p.stdout, p)
    src.write_bytes(data)
    require(json.loads(command(app, app / "build" / exe)) == sorted(lines), "retry")
    return data, result


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        data, result = projects(compiler, root)
        stages = profile(compiler, root, args.sanitize)
        # Revision 58 took 8,210 attempts and 53,936 bytes for this queue.
        # Include the 4 KiB caller buffer, collection headers and host variation.
        peak, attempts = stages["queue"]
        require(peak < 12288 and attempts < 32, stages)
        require(stages["read"][1] < 2000 and stages["sort"][1] < 6000 and
                stages["write"][1] < 9500, stages)
        allocations(compiler, root, args.sanitize, FIX / "wave_c.meo", "Wave C")
        (root / "input.txt").write_bytes(b"z\r\na")
        allocations(compiler, root, args.sanitize, FIX / "utility_c.meo", "Utility", b'["a","z"]',
                    (root / "input.txt", data, result))
