"""Compare complete compiler/stdlib pairs on the same native filesystem."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
from statistics import median
import subprocess
import tempfile
from time import perf_counter

from tests.runtime.cases.runtime_selection import benchmark_cases


def compare(root, compilers):
    tools = []
    for index, path in enumerate(compilers):
        pair = root / f"pair{index}"
        pair.mkdir()
        tools.append(Path(shutil.copy2(path, pair)))
        shutil.copytree(path.parent / "stdlib", pair / "stdlib")

    source, output = root / "main.meo", root / "main.c"
    for case, (body, _) in benchmark_cases().items():
        source.write_text(body)
        samples = {tool: [] for tool in tools}
        for trial in range(8):
            for tool in reversed(tools) if trial % 2 else tools:
                start = perf_counter()
                subprocess.run([tool, "--emit-c", source, output], check=True)
                elapsed = perf_counter() - start
                code = output.read_bytes()
                for symbol in (b"meo_text_to_upper(", b"meo_case_upper[]"):
                    if (symbol in code) != (case == "case"):
                        raise RuntimeError(f"{tool}: incorrect {symbol!r} selection for {case}")
                if b"meo_stream_wait(" in code:
                    raise RuntimeError(f"{tool}: unused stream support in {case}")
                if trial >= 2:
                    samples[tool].append(elapsed * 1000)
        print("PASS", case, "emit ms", *(round(median(samples[t]), 2) for t in tools), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compilers", type=Path, nargs="+", required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        compare(Path(directory), [path.resolve() for path in args.compilers])
