"""Phase 22 Wave A installed project, independent vectors and allocation audit."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import base64
from datetime import datetime, timedelta, timezone
import re
import subprocess
import tempfile
from types import SimpleNamespace
from urllib.parse import quote_from_bytes

from tests.interop.bindings.native_author_tests import require
from tests.interop.events.native_event_queue_tests import compile_probe

HERE = TESTS
SOURCE = HERE / "stdlib/utilities/codec" / "wave.meo"


def vectors():
    # Exercise all byte values, both padding lengths and an empty buffer.
    code = ["void oracle() {", "own NativeBuffer outOwner = new NativeBuffer(256);"]
    for n in (0, 1, 2, 3, 254, 255, 256):
        raw = bytes(range(n))
        rows = [(raw.hex().upper(), "hex", "decodeHex", ""),
                (quote_from_bytes(raw, safe=""), "percent", "decodePercent", ""),
                (base64.b64encode(raw).decode(), "base64", "decodeBase64", "false, "),
                (base64.urlsafe_b64encode(raw).decode().rstrip("="), "base64", "decodeBase64", "true, ")]
        for text, enc, dec, flag in rows:
            code.append(f'if (encoding.{dec}("{text}", {flag}outOwner) != {n} || '
                        f'encoding.{enc}(outOwner, {n}, {flag}{len(text)}) != "{text}" || '
                        f'encoding.hex(outOwner, {n}, {2*n}) != "{raw.hex().upper()}") '
                        f'{{ throw Failed("{enc} {n}"); }}')
    epoch = datetime(1970, 1, 1, tzinfo=timezone.utc)
    for i, iso in enumerate(("0001-01-01T00:00:00.000Z", "1582-10-15T12:13:14.500-03:30",
                             "1960-02-29T00:00:00.010+14:00", "1970-01-01T00:00:00.001Z",
                             "2024-12-31T23:59:59.321-14:00", "9999-12-31T23:59:59.999Z")):
        dt = datetime.fromisoformat(iso.replace("Z", "+00:00"))
        ms = (dt - epoch) // timedelta(milliseconds=1)
        offset = dt.utcoffset() // timedelta(minutes=1)
        code.append(f'int64 tValue{i} = time.parseIso("{iso}");')
        code.append(f'if (tValue{i} != {ms} || time.formatIso(tValue{i}, {offset}) '
                    f'!= "{iso}") {{ throw Failed("date {i}"); }}')
    return "\n".join(code + ["}"])


def command(root, *args):
    p = subprocess.run(args, cwd=root, capture_output=True, timeout=120)
    require(p.returncode == 0, (args, p.stderr[-2500:], p.stdout[-500:]))
    return p.stdout.strip()


def project(compiler, root):
    command(root, compiler, "create", "cli", "wave")
    app = root / "wave"
    source = SOURCE.read_text(encoding="utf8").replace("void main() {", "void main() {\n    oracle();")
    (app / "src/wave/main.meo").write_bytes(("module wave;\n" + source + "\n" + vectors()).encode())
    command(app, compiler, "build")
    require(command(app, compiler, "run") == b"wave-ok", "release")
    command(app, compiler, "build", "--debug")
    require(command(app, app / "build/debug" / ("wave" + compiler.suffix)) == b"wave-ok", "debug")
    print("PASS Wave A installed debug/release, binary and Gregorian vectors", flush=True)


def allocations(compiler, root, sanitize, source=SOURCE, label="Wave A", expected=b"wave-ok", workload=None, headers=(), flags=()):
    command(root, compiler, "--emit-c", *(arg for h in headers for arg in ("--c-header", h)),
            source, root / "program.c")
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "audit",
                               HERE / "memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", sanitize,
                               "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
                               "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE", *flags)

    def check(*args):
        p = subprocess.run([probe, *args], cwd=root, env=env, capture_output=True, timeout=20)
        require(re.search(rb"peak \d+ final 0\s*$", p.stderr, re.M) and
                b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr, p)
        if p.returncode == 0:
            require(p.stdout.strip() == expected, p)
        else:
            require(args and args[0] != "count" and p.returncode == 1 and
                    (b"MEO " in p.stderr or b"OutOfMemoryException" in p.stderr) and
                    b"uncaught exception 'Failed'" not in p.stderr, p)
        require(not list(root.glob(".stage-*")), ("temporary tree leaked", args))
        return p

    if workload is not None:
        path, data, result = workload
        original = path.read_bytes()
        path.write_bytes(data)
        p = subprocess.run([probe, "count"], cwd=root, env=env, capture_output=True, timeout=20)
        require(p.returncode == 0 and p.stdout == result and re.search(rb"peak \d+ final 0\s*$", p.stderr, re.M)
                and b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr, p)
        # Same 128-row workload as the throughput run (revision 58 peaked
        # at 50,668 tracked bytes and made 17,226 allocation attempts).
        require(int(re.search(rb"peak (\d+)", p.stderr)[1]) < 45000 and
                int(re.search(rb"allocation attempts (\d+)", p.stderr)[1]) < 10000, p)
        print("full utility", p.stderr.decode().strip(), flush=True)
        path.write_bytes(original)
    normal = check("count")
    n = int(re.search(rb"allocation attempts (\d+)", normal.stderr)[1])
    require(n > 0, n)
    print(normal.stderr.decode().strip(), flush=True)
    for i in range(1, n + 1):
        check(str(i), "once")
        check(str(i), "repeat")
    check()
    print("PASS", label, "allocation failures, repeated denial and retry", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="wave a ") as tmp:
        path = Path(tmp).resolve()
        exe = args.compiler.resolve(strict=True)
        project(exe, path)
        allocations(exe, path, args.sanitize)
