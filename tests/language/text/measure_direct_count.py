"""Compare a heap-backed count workload across paired compiler installations."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import shutil
import statistics
import subprocess
import tempfile
import time


def measure(root, compiler, cc):
    source = root / "main.meo"
    source.write_text('''exception Wrong {}
void main() {
    string textValue2 = "abc".repeat(8);
    int64 iValue = 0;
    while (iValue < 500000) {
        if (textValue2.count("bc") != 8) { throw Wrong(); }
        iValue = iValue + 1;
    }
}''')
    output = root / "program.c"
    exe = root / "check.exe"
    shutil.copy2(TESTS / "memory/allocations/providers/allocation_probe.c", root)
    subprocess.run([compiler, "--emit-c", source, output], check=True)
    subprocess.run([cc, "-std=c99", "-O2", "-DMEO_COUNT_ATTEMPTS", root / "allocation_probe.c",
                    "-lm", "-o", exe], check=True)
    samples = []
    for _ in range(5):
        start = time.perf_counter()
        result = subprocess.run([exe, "count"], check=True, capture_output=True, text=True)
        samples.append(time.perf_counter() - start)
    print(compiler, output.stat().st_size, exe.stat().st_size, result.stderr.strip(),
          round(statistics.median(samples) * 1000, 2), "ms")
    assert result.stderr.strip() == "allocation attempts 1"


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--before", type=Path, help="Original direct wrapper compiler")
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        for candidate in (args.baseline, args.before, args.compiler):
            if candidate is None:
                continue
            measure(Path(directory), candidate.resolve(), args.cc.resolve())
