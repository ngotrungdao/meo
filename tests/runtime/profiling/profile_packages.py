"""Measure exclusive driver costs in a disposable Clang build. See the L8.1 baseline."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
import time

from tests.runtime.cases.runtime_selection import benchmark_cases


ROOT = TESTS.parent
WINDOWS = sys.platform == "win32"
PHASES = {
    "common/source_build.c": ["driver_run_source_build", "prepare_source"],
    "../compiler/src/core/compiler_modules.c": ["compiler_default_binding", "compiler_select_sources"],
    "../compiler/src/frontend/parser.c": ["parse_program"],
    "../compiler/src/sema/sema_specialization.c": ["discover_specializations"],
    "../compiler/src/codegen/c/emit_c.c": ["emit_program"],
    "../compiler/src/lowering/emit_c_functions.c": ["emit_c_lower_program_functions"],
    "common/package_graph.c": ["package_resolve_module", "package_load_module",
                               "package_load_default_binding", "load_binding_index", "load_catalog"],
    ("host/windows/package_build.c" if WINDOWS else "host/linux/package_linux_paths.c"):
        ["package_stdlib_path"],
    "common/package_manifest.c": ["meo_parse_manifest"],
    ("host/windows/package_sources.c" if WINDOWS else "host/linux/package_linux_sources.c"):
        ["package_list_sources"],
    "common/package_native.c": ["package_read_native_sources", "append_native_paths",
                                "index_blocks", "select_blocks", "index_helpers", "follow_references"],
}
NAMES = [name for group in PHASES.values() for name in group]

# A single CLI emission runs on one driver thread. Subtract nested scopes
# before accumulating. Print only after the outermost scope finishes.
TIMERS = r"""
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static long long tick(void) {
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return n.QuadPart;
}
static double scale(void) {
    LARGE_INTEGER hz;
    QueryPerformanceFrequency(&hz);
    return 1e6 / hz.QuadPart;
}
#else
static long long tick(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}
static double scale(void) { return 0.001; }
#endif
static long long elapsed[PROFILE_COUNT], previous;
static unsigned calls[PROFILE_COUNT];
static int active = -1;
int profile_enter(int phase) {
    long long now = tick();
    int parent = active;
    if (parent >= 0) elapsed[parent] += now - previous;
    previous = now;
    active = phase;
    calls[phase]++;
    return parent;
}
void profile_leave(int *parent) {
    long long now = tick();
    elapsed[active] += now - previous;
    previous = now;
    active = *parent;
    if (active < 0) {
        double unit = scale();
        for (int i = 0; i < PROFILE_COUNT; ++i)
            fprintf(stderr, "PROFILE %d %u %.3f\n", i, calls[i], elapsed[i] * unit);
    }
}
"""


def instrument(root):
    for part in ("compiler", "driver", "runtime", "scripts", "stdlib", "third_party/tomlc17"):
        shutil.copytree(ROOT / part, root / part, ignore=shutil.ignore_patterns("__pycache__"))
    for filename, names in PHASES.items():
        path = root / "driver" / filename
        code = path.read_text(encoding="utf-8")
        for name in names:
            pattern = rf"(?m)^[\w *]+\b{name}\([^;{{}}]*\)\s*{{"
            timer = f"\n    int parent_phase __attribute__((cleanup(profile_leave))) = profile_enter({NAMES.index(name)});"
            code, count = re.subn(pattern, lambda m: m[0] + timer, code)
            if count != 1:
                raise RuntimeError(f"Expected one definition of {name}, found {count}")
        prefix = "int profile_enter(int);\nvoid profile_leave(int *);\n"
        if names[0] == "driver_run_source_build":
            prefix = "#define _POSIX_C_SOURCE 200809L\n#include <time.h>\n" + prefix
            code += f"\n#define PROFILE_COUNT {len(NAMES)}\n" + TIMERS
        path.write_text(prefix + code, encoding="utf-8")


def profile(compiler, src, out, expected):
    proc = subprocess.run([compiler, "--emit-c", src, out], stderr=subprocess.PIPE, check=True)
    if out.read_bytes() != expected:
        raise RuntimeError("Instrumented emission differs from normal build")
    rows = re.findall(rb"(?m)^PROFILE (\d+) (\d+) ([\d.]+)\r?$", proc.stderr)
    if [int(row[0]) for row in rows] != list(range(len(NAMES))):
        raise RuntimeError(proc.stderr)
    return [(int(count), float(us)) for _, count, us in rows]


def profile_cases(text=False):
    if text:
        return {
            "empty": ("void main() {}", b""),
            "literal": ('import std.console { print }; void main() { print("ABC"); }', b"ABC"),
            "repeat": ('void main() { "abc".repeat(2); }', b""),
            "count": ('void main() { "abc".count("a"); }', b""),
            "text": ('import std.console { print }; void main() { print("abc".repeat(2).count("a")); }', b"2"),
        }
    cases = benchmark_cases()
    cases.update({
        "unused": ("import std.console { print }; void main() {}", b""),
        "qualified": ("import std.console as io; void main() {}", b""),
        "mixed": ("import std.console as io; import std.console { print }; void main() {}", b""),
        "literal": ('import std.console { print }; void main() { print("ABC"); }', b"ABC"),
        "upper": ('void main() { "abc".toUpper(); }', b""),
    })
    return cases


def elapsed(command):
    start = time.perf_counter()
    subprocess.run(command, check=True)
    return (time.perf_counter() - start) * 1000


def compare(root, compiler, reference, cc, text=False, pairs=10, matched=False):
    """Pair fresh processes with a shared library or two matched installations."""
    suffix = ".exe" if WINDOWS else ""
    # Emitted diagnostics include absolute library paths. Swap only disposable
    # copies between runs so both revisions see the exact same path.
    library = root / "stdlib"
    libraries = [root / "before-lib", root / "after-lib"]
    if matched:
        for path, dest in zip((reference, compiler), libraries):
            shutil.copytree(path.parent / "stdlib", dest)
    else:
        shutil.copytree(compiler.parent / "stdlib", library)
    builds = [Path(shutil.copy2(path, root / (name + suffix)))
              for name, path in (("before", reference), ("after", compiler))]
    print("compiler_bytes", *(path.stat().st_size for path in builds))
    print("case before_ms after_ms paired_delta_ms faster_pairs c_bytes exe_bytes clang_ms")
    src, out = root / "main.meo", root / "main.c"
    for name, (body, expected) in profile_cases(text).items():
        src.write_text(body)
        samples = [[], []]
        code = None
        for pair in range(2 + pairs):
            for i in (pair % 2, 1 - pair % 2):
                out.unlink(missing_ok=True)
                if matched:
                    libraries[i].rename(library)
                duration = elapsed([builds[i], "--emit-c", src, out])
                if matched:
                    library.rename(libraries[i])
                emitted = out.read_bytes()
                if code is None:
                    code = emitted
                elif code != emitted:
                    raise RuntimeError(f"Generated C changed for {name}")
                if pair >= 2:
                    samples[i].append(duration)
        # Identical C needs only one backend measurement series.
        times, sizes = [], set()
        for trial in range(3):
            exe = root / f"{name}{trial}.exe"
            times.append(elapsed([cc, "-std=c99", "-O2", out, "-lm", "-o", exe]))
            sizes.add(exe.stat().st_size)
            if subprocess.check_output([exe], timeout=10).strip() != expected:
                raise RuntimeError(f"Unexpected output for {name}")
        if len(sizes) != 1:
            raise RuntimeError(f"Executable size changed for {name}")
        deltas = [b - a for a, b in zip(*samples)]
        print(name, *(round(median(values), 3) for values in (*samples, deltas)),
              sum(d < 0 for d in deltas), len(code), sizes.pop(), round(median(times), 2), flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path, help="matching unmodified compiler")
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--reference", type=Path, help="optional earlier compiler for byte comparison")
    parser.add_argument("--compare", action="store_true", help="time paired uninstrumented emissions")
    parser.add_argument("--text", action="store_true", help="Split the L8 text workload into its individual operations")
    parser.add_argument("--matched", action="store_true", help="Compare each compiler with its own installed stdlib")
    parser.add_argument("--tcp", type=Path, help="Profile the saved Phase 10 tcp.meo workload")
    parser.add_argument("--pairs", type=int, default=10, help="Measured emission pairs after two warmups")
    args = parser.parse_args()
    if args.tcp and (args.compare or args.text):
        parser.error("--tcp requires standalone instrumentation")
    if args.matched and not args.compare:
        parser.error("--matched requires --compare")
    if args.pairs < 1:
        parser.error("--pairs must be positive")
    if args.compare and not args.reference:
        parser.error("--compare requires --reference")
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-profile-") as folder:
        root = Path(folder)
        if args.compare:
            return compare(root, compiler, args.reference, args.cc.resolve(), args.text, args.pairs, args.matched)
        instrument(root)
        tools = root / "bin"
        tools.mkdir()
        probe = tools / ("meo.exe" if WINDOWS else "meo")
        flags = (["--llvm-root", compiler.parent, "--output-dir", tools] if WINDOWS else
                 ["--clang", args.cc.resolve(), "--output", probe])
        subprocess.run([sys.executable, root / "scripts/build.py", *flags], check=True)
        # Generated diagnostics include absolute module paths. Both binaries
        # must resolve the very same installed files for byte comparison.
        normal = tools / ("normal.exe" if WINDOWS else "normal")
        shutil.copy2(args.reference or compiler, normal)
        src, out = root / "main.meo", root / "main.c"
        print("case total_us", *NAMES, flush=True)
        cases = profile_cases(args.text)
        if args.tcp:
            (root / "app").mkdir()
            src = root / "app/main.meo"
            cases = {"tcp": (args.tcp.read_text(encoding="utf8"), b"cancelled\n8388608\n117\n8388608")}
        for name, (body, expected) in cases.items():
            src.write_text(body)
            subprocess.run([normal, "--emit-c", src, out], check=True)
            reference = out.read_bytes()
            profile(probe, src, out, reference)
            samples = [profile(probe, src, out, reference) for _ in range(15)]
            total = median(sum(us for _, us in sample) for sample in samples)
            columns = []
            for column in zip(*samples):
                counts, times = zip(*column)
                if len(set(counts)) != 1:
                    raise RuntimeError(f"Unstable call counts for {name}")
                columns.append(f"{counts[0]}/{median(times):.2f}")
            if name in ("unused", "qualified", "mixed"):
                calls = dict(zip(NAMES, (count for count, _ in samples[0])))
                if not calls["package_load_module"] or calls["package_read_native_sources"]:
                    raise RuntimeError(f"Wrong source or native loading for {name}")
            print(name, round(total, 2), *columns, flush=True)
            exe = root / (name + ".exe")
            subprocess.run([args.cc.resolve(), "-std=c99", "-O2", out, "-lm",
                            *(["-lws2_32"] if WINDOWS and args.tcp else []), "-o", exe], check=True)
            if subprocess.check_output([exe], timeout=10).replace(b"\r\n", b"\n").strip() != expected:
                raise RuntimeError(f"Unexpected output for {name}")


if __name__ == "__main__":
    main()
