"""Measure cumulative line-sort stages and a fixed byte queue independently."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

from types import SimpleNamespace
import re
import subprocess
import tempfile

from tests.stdlib.utilities.codec_tests import HERE, command, compile_probe, require


def profile(compiler, root, sanitize=False):
    data = "\r\n".join(f"{(i * 73) % 128:03d}-café" for i in range(128)).encode()
    (root / "input.txt").write_bytes(data)
    utility = (HERE / "stdlib/utilities/codec/utility_c.meo").read_text(encoding="utf-8-sig")
    stages = {}
    for name, marker in (("read", "    order.sort"), ("sort", "    json.Writer"),
                         ("write", "    console.writeExact")):
        stages[name] = utility.split(marker)[0] + "}\n"
    stages["queue"] = """import std.io;
void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(4096);
    weak NativeBuffer bytesView = bytesOwner;
    own io.Buffer queue = new io.Buffer(4096);
    queue.writeAll(bytesView, 0, 4096);
    queue.readExact(bytesView, 0, 4096);
}
"""
    results = {}
    for name, code in stages.items():
        source = root / "sample.meo"
        source.write_bytes(code.encode())
        command(root, compiler, "--emit-c", source, root / "program.c")
        exe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), name,
                                 HERE / "memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", sanitize,
                                 "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
                                 "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE")
        p = subprocess.run([exe, "count"], cwd=root, env=env, capture_output=True, timeout=20)
        require(not p.returncode and b"final 0" in p.stderr and b"Sanitizer" not in p.stderr and
                b"runtime error:" not in p.stderr, p)
        peak = int(re.search(rb"peak (\d+)", p.stderr)[1])
        attempts = int(re.search(rb"allocation attempts (\d+)", p.stderr)[1])
        print(name, peak, attempts, flush=True)
        results[name] = peak, attempts
    return results


if __name__ == "__main__":
    import sys
    with tempfile.TemporaryDirectory() as tmp:
        profile(Path(sys.argv[1]).resolve(), Path(tmp).resolve())
