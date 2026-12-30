"""Compare retained and current distributions on unchanged V1 callers."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import ctypes
import os
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time


def measure(command):
    start = time.perf_counter()
    if sys.platform.startswith("linux"):
        # A direct fork from Python can make its inherited RSS dominate
        # wait4 for small compilers. Use a small native parent instead.
        with tempfile.NamedTemporaryFile() as report:
            subprocess.run(["/usr/bin/time", "-f", "%M", "-o", report.name, *command], check=True)
            return round(1000 * (time.perf_counter() - start), 2), int(report.read())
    with subprocess.Popen(command) as child:
        if os.name == "nt":
            status = child.wait()
            # PROCESS_MEMORY_COUNTERS starts with two DWORDs and eight SIZE_Ts.
            counters = (ctypes.c_size_t * 9)()
            size = ctypes.sizeof(counters)
            if not ctypes.windll.psapi.GetProcessMemoryInfo(
                    ctypes.c_void_p(int(child._handle)), counters, size):
                raise ctypes.WinError()
            peak = counters[1] // 1024
        else:
            _, status, usage = os.wait4(child.pid, 0)
            child.returncode = status = os.waitstatus_to_exitcode(status)
            peak = usage.ru_maxrss // (1024 if sys.platform == "darwin" else 1)
        if status:
            raise subprocess.CalledProcessError(status, command)
        return round(1000 * (time.perf_counter() - start), 2), peak


def examples(args, root):
    directory = TESTS.parent / "examples"
    checked = 0
    for source in sorted(directory.rglob("main.meo")):
        number = source.relative_to(directory).parts[0].split("_")[0]
        if number in {"53", "54", "55", "56", "57", "58", "63", "97"}:
            continue  # Package or native inputs need the example harness.
        units = sorted(source.parent.glob("*.meo")) if number == "18" else [source]
        for tool in (args.reference, args.compiler):
            subprocess.run([tool, "--emit-c", *units, root / "example.c"], check=True, timeout=30)
        checked += 1
    print("PASS paired standalone examples", checked)
    results = []
    for label, tool in (("old", args.reference), ("current", args.compiler)):
        project = root / label
        shutil.copytree(directory / "97_generic_catalog", project)
        app = project / "app"
        subprocess.run([tool.resolve(), "build"], cwd=app, check=True, timeout=90)
        exe = app / "build" / ("app.exe" if os.name == "nt" else "app")
        results.append(subprocess.check_output([exe], timeout=10))
    assert results[0] and results[0] == results[1]
    print("PASS generic catalog output")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("compiler", "reference", "cc"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--examples-only", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        if args.examples_only:
            return examples(args, root)
        if sys.platform.startswith("linux"):
            # Avoid measuring WSL host filesystem translation for library reads.
            for label in ("reference", "compiler"):
                tool = getattr(args, label)
                local = root / label
                local.mkdir()
                shutil.copytree(tool.parent / "stdlib", local / "stdlib")
                setattr(args, label, Path(shutil.copy2(tool, local)))
        isolated = Path(shutil.copy2(args.compiler, root))
        source, output, exe = root / "main.meo", root / "main.c", root / "main.exe"
        for name, body in [
            ("empty", "void main() {}"),
            ("storage", 'void main() { string v_s = "abc"; int64 v_n = v_s.byteLength(); }'),
            ("text", 'import std.console { print }; void main() { print("abc".repeat(2).count("a")); }'),
        ]:
            source.write_text(body)
            if name != "text":
                subprocess.run([isolated, "--emit-c", source, output], check=True)
                core = output.read_bytes()
            rows = {"reference": [], "current": []}
            for iteration in range(3):
                pairs = [("reference", args.reference), ("current", args.compiler)]
                for label, compiler in pairs[::1 if iteration % 2 == 0 else -1]:
                    emit, peak = measure([compiler, "--emit-c", source, output])
                    if label == "current" and name != "text":
                        assert output.read_bytes() == core
                    link, _ = measure([args.cc, "-std=c99", output, "-lm", "-o", exe])
                    result = subprocess.run([exe], check=True, capture_output=True, timeout=10)
                    assert result.stdout.splitlines() == ([b"2"] if name == "text" else [])
                    rows[label].append((output.stat().st_size, exe.stat().st_size, emit, link, peak))
            for label, samples in rows.items():
                print("PASS", name, label, *map(median, zip(*samples)))


if __name__ == "__main__":
    main()
