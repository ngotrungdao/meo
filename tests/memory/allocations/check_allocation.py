"""Compare V1 and package trim allocations, then sweep runtime failures."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import re
import shutil
import subprocess
import tempfile

ROOT = TESTS.parent
PROGRAM = '''exception Wrong {}
void main() {
    string aValue = "  long text  ".trim();
    string bValue = aValue.trimSpace().trim();
    if (aValue != "long text" || bValue != "long text") { throw Wrong(); }
}
'''


def build(compiler, cc, folder):
    source, generated, executable = (folder / name for name in ("main.meo", "program.c", "probe"))
    source.write_text(PROGRAM, encoding="utf-8")
    result = subprocess.run([compiler, "--emit-c", source, generated], capture_output=True, text=True)
    assert result.returncode == 0, result.stderr
    shutil.copyfile(ROOT / "tests/memory/allocations/providers/allocation_probe.c", folder / "probe.c")
    subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                    folder / "probe.c", "-lm", "-o", executable], cwd=folder,
                   capture_output=True, text=True, check=True)
    report = subprocess.run([executable, "count"], cwd=folder, capture_output=True, text=True)
    assert report.returncode == 0, (report.stdout, report.stderr)
    count = re.search(r"allocation attempts (\d+)", report.stderr)
    assert count, report.stderr
    return executable, int(count.group(1))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        counts = []
        for name, compiler in (("v1", args.reference), ("package", args.candidate)):
            folder = root / name
            folder.mkdir()
            executable, count = build(compiler.resolve(), args.cc.resolve(), folder)
            counts.append(count)
            for at in range(1, count + 1):
                for repeat in (False, True):
                    result = subprocess.run([executable, str(at), *(["repeat"] if repeat else [])],
                                            cwd=folder, capture_output=True, text=True)
                    assert result.returncode != 0, (name, at, repeat, result.stdout)
                    assert "allocation" in result.stderr.lower(), (name, at, repeat, result.stderr)
                    assert "allocation accounting mismatch" not in result.stderr, (name, at, repeat, result.stderr)
                    assert "live allocation at exit" not in result.stderr, (name, at, repeat, result.stderr)
            result = subprocess.run([executable, str(count + 1)], cwd=folder,
                                    capture_output=True, text=True)
            assert result.returncode == 0, (name, result.stderr)
    print(f"PASS trim runtime allocation attempts V1={counts[0]} package={counts[1]}; "
          "single and persistent failure sweeps clean")


if __name__ == "__main__":
    main()
