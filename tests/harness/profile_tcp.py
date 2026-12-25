"""Compare TCP emission at one installation path, balancing launch order."""
import argparse
from itertools import permutations
from pathlib import Path
import shutil
from statistics import median
import subprocess
import tempfile
from time import perf_counter_ns


def compare(root, args):
    tools = []
    for index, tool in enumerate((args.baseline, args.reference, args.compiler)):
        tools.append(Path(shutil.copy2(tool, root / f"tool{index}{tool.suffix}")))
        shutil.copytree(tool.parent / "stdlib", root / f"library{index}")

    app = root / "app"
    app.mkdir()
    source = Path(shutil.copy2(args.tcp, app / "main.meo"))
    output = root / "main.c"
    active = root / "stdlib"
    samples = [[], [], []]
    expected = {}
    for cycle in range(args.cycles + 1):
        for order in permutations(range(3)):
            for i in order:
                library = root / f"library{i}"
                library.rename(active)
                output.unlink(missing_ok=True)
                start = perf_counter_ns()
                # A timeout makes some Python versions poll with exponential
                # backoff, quantizing short compiler runs into the same bucket.
                subprocess.run([tools[i], "--emit-c", source, output], check=True)
                elapsed = (perf_counter_ns() - start) / 1e6
                active.rename(library)
                code = output.read_bytes()
                # Revision 45 had different native sources. Require stable C
                # there and exact pre/post optimization equality on revision 49.
                if expected.setdefault(i == 0, code) != code:
                    raise RuntimeError(f"Generated C changed for {tools[i]}")
                if cycle:
                    samples[i].append(elapsed)

    print("emissions per compiler", len(samples[0]), "identical candidate C bytes", len(expected[False]))
    for i, label in enumerate(("baseline", "reference", "candidate")):
        print(label, "median ms", round(median(samples[i]), 3))
        if i != 2:
            delta = [b - a for a, b in zip(samples[i], samples[2])]
            print("candidate minus", label, "ms", round(median(delta), 3),
                  "faster pairs", sum(value < 0 for value in delta))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("baseline", "reference", "compiler", "tcp"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--cycles", type=int, default=10, help="Six launch orders per measured cycle")
    args = parser.parse_args()
    if args.cycles < 1:
        parser.error("Use at least one measured cycle")
    with tempfile.TemporaryDirectory(prefix="meo-tcp-") as tmp:
        compare(Path(tmp), args)
