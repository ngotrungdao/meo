"""Compare sparse and broad default binding use in matched installations."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
from statistics import median
import subprocess
import sys
import tempfile
from time import perf_counter

from tests.interop.bindings.check_scalar_bindings import FIXTURES


from tests.language.classes.string_method_tests import program


def compare(root, compilers, cc, case, body):
    src = root / "main.meo"
    src.write_text(body, encoding="utf-8")
    times = {tool: [] for tool in compilers}
    for trial in range(7):
        for tool in reversed(compilers) if trial % 2 else compilers:
            start = perf_counter()
            subprocess.run([tool, "--emit-c", src, tool.parent / "program.c"], check=True)
            times[tool].append(perf_counter() - start)
    expected = None
    for tool in compilers:
        work = tool.parent
        out, exe = work / "program.c", work / "run.exe"
        start = perf_counter()
        subprocess.run([cc, "-std=c99", "-O2", out, "-lm", "-o", exe], check=True)
        link = perf_counter() - start
        size = exe.stat().st_size
        runs = []
        for trial in range(6):
            start = perf_counter()
            output = subprocess.check_output([exe], timeout=30)
            runs.append(perf_counter() - start)
            assert output == b""
        subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                        "-I", work, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe], check=True)
        probe = subprocess.run([exe, "count"], check=True, capture_output=True)
        assert probe.stdout == output and probe.stderr.startswith(b"allocation attempts ")
        attempts = int(probe.stderr.split()[-1])
        if expected is None:
            expected = attempts
        assert attempts == expected, (expected, attempts)
        print(f"PASS {case} {work.name} C={out.stat().st_size} exe={size} "
              f"emit={median(times[tool][1:])*1000:.2f}ms compile/link={link*1000:.2f}ms "
              f"run={median(runs[1:])*1000:.2f}ms attempts={attempts}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--compilers", type=Path, nargs="+", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        tools = []
        for i, path in enumerate(args.compilers):
            work = root / f"pair{i}"
            work.mkdir()
            tools.append(Path(shutil.copy2(path, work)))
            shutil.copytree(path.parent / "stdlib", work / "stdlib")
        compare(root, tools, args.cc.resolve(), "count",
                'exception Wrong {} void main() { if ("ab".count("b") != 1) { throw Wrong(); } }')
        compare(root, tools, args.cc.resolve(), "matrix", "\n".join(program()))


if __name__ == "__main__":
    main()
