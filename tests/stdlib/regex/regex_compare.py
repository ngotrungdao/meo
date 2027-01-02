"""Compare two std.regex source trees under one installed compiler."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import shutil
import statistics
import subprocess
import tempfile
import time

from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_generation_tests import run


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--before", required=True, type=Path, help="previous regex/src/regex")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    fixture = TESTS / "stdlib/regex/regex/profile.meo"
    source = fixture.read_text(encoding="utf8").replace("import std.regex;", "import regex;")
    source = source.replace("iValue < 32", "iValue < 512")
    expected = str(512 * 13)
    with tempfile.TemporaryDirectory(prefix="regex-compare-") as temp:
        root = Path(temp)
        apps = {}
        for name, folder in (("prior", args.before), ("current", compiler.parent / "stdlib/regex/src/regex")):
            run(compiler, "create", "cli", name, cwd=root)
            app = root / name
            shutil.copytree(folder, app / "src/regex")
            (app / "src" / name / "main.meo").write_text(f"module {name};\n" + source, encoding="utf8")
            run(compiler, "build", cwd=app)
            require(run(compiler, "run", cwd=app) == expected, name)
            apps[name] = app / "build" / (name + compiler.suffix)
        samples = {name: [] for name in apps}
        for i in range(8):
            for name in (reversed(apps) if i % 2 else apps):
                start = time.perf_counter_ns()
                result = subprocess.run([apps[name]], cwd=root / name, timeout=20,
                                        capture_output=True, text=True, check=True)
                samples[name].append((time.perf_counter_ns() - start) / 1e6)
                require(result.stdout.strip() == expected, result)
        for name, values in samples.items():
            print(f"{name} iterations=512 median_ms={statistics.median(values):.3f} "
                  f"exe_bytes={apps[name].stat().st_size} output={expected}")


if __name__ == "__main__":
    main()
