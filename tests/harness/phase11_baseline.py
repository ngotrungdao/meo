"""Bounded 11.1 comparison. No network workloads, fault sweeps or package updates."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
from time import perf_counter


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(ok, detail):
    if not ok:
        raise RuntimeError(detail)


def identity(tool, folder):
    library = tool.parent / "stdlib"
    files = sorted(p for p in library.rglob("*") if p.is_file())
    manifest = folder / "library.sha256"
    manifest.write_bytes("".join(f"{digest(p)}  {p.relative_to(library).as_posix()}\n"
                                 for p in files).encode())
    catalog = (library / "providers.toml").read_text(encoding="utf8")
    revision = int(re.search(r"(?m)^stdlib_revision\s*=\s*(\d+)", catalog)[1])
    return dict(compiler=digest(tool), library=digest(manifest), files=len(files), revision=revision)


def run(cmd, cwd, expected=0):
    start = perf_counter()
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True, timeout=60)
    elapsed = round((perf_counter() - start) * 1000, 2)
    check(p.returncode == expected, (cmd[0], p.returncode, p.stdout, p.stderr))
    return p, elapsed


def ledger(exe, folder, output, args=()):
    p, _ = run([exe, *args], folder)
    report = p.stderr
    if sys.platform != "win32":
        # POSIX ASan prints this once on the first task context switch.
        warning = re.match(r"==\d+==WARNING: ASan doesn't fully support makecontext/swapcontext "
                           r"functions and may produce false positives in some cases!\n", report)
        if warning:
            print(warning[0], end="", file=sys.stderr)
            report = report[warning.end():]
    match = re.fullmatch(r"peak (\d+) final 0\s+allocation attempts (\d+)\s*", report)
    check(match and p.stdout.strip() == output, (p.stdout, p.stderr))
    return dict(peak_bytes=int(match[1]), attempts=int(match[2]), final_bytes=0)


def compiler_check(src, folder, cc):
    from compiler_sources import sources
    # Reuse the instrumented arena and run_generation, without invoking its fault sweep.
    unit = folder / "sequence.c"
    unit.write_text('''#define COMPILER_PROBE
#define MEO_ALLOCATION_PROBE_ENTRY unused_sweep
#include "allocation_probe.c"
int main(int argc, char **argv) {
    if (argc != 3 || atexit(check_cleanup)) return 90;
    report_attempts = 1;
    for (int i = 0; i < 3; ++i) {
        if (!run_generation(argv[i == 1 ? 2 : 1], i != 1, 0) ||
            live_count || live_bytes || total_allocations != total_frees) return 91;
        if (i != 1 && rename("compiler-output.c", i ? "second.c" : "first.c")) return 92;
    }
    return 0;
}
''', encoding="utf8")
    includes = ["compiler/include", "compiler/src", "driver", "runtime",
                "third_party/tomlc17", "tests/fixtures"]
    units = [p for group in ("core", "frontend", "sema", "codegen") for p in sources(group)]
    exe = folder / "sequence.exe"
    run([*cc, *["-I" + str(src / i) for i in includes], unit, *units, "-lm",
         *(["-liconv"] if sys.platform == "darwin" else []), "-o", exe], folder)
    invalid = folder / "bad.meo"
    invalid.write_text('void main() { "abc".count(); }', encoding="utf8")
    p, _ = run([exe, src / "tests/fixtures/phase9_resolution_compiler.meo", invalid], folder)
    check("count" in p.stderr and "final 0" in p.stderr, p.stderr)
    check(digest(folder / "first.c") == digest(folder / "second.c"), "A/B/A output changed")
    return p.stderr.strip()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("source", "compiler", "reference", "save"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    src, tool, ref, out = (p.resolve() for p in (args.source, args.compiler, args.reference, args.save))
    check(tool != ref and tool.parent != ref.parent, "separate installations required")
    out.mkdir(parents=True, exist_ok=False)
    sys.path[:0] = [str(src / "scripts"), str(src / "tests/harness")]
    from verify_phase9 import measure
    cc = [Path("/usr/bin/clang")]
    if os.name == "nt":
        bin_dir = tool.parent / "llvm/bin"
        cc = [bin_dir / "clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(tool.parent / "mingw"), "--ld-path=" + str(bin_dir / "ld.lld.exe"),
              "-rtlib=libgcc", "-static"]
    version, _ = run([*cc, "--version"], out)
    cc += ["-std=c99"]
    probe = [*cc, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS", "-DMEO_REPORT_LIVE_BYTES"]
    report = dict(host=platform.platform(), clang=version.stdout.splitlines()[:2],
                  python=sys.version.split()[0], embedded=digest(src / "compiler/src/embedded_basic.h"))
    cases = [
        ("basic", 'import std.console { print };\nvoid main() { print(42); }',
         'void main() { print(false, true); }', "42"),
        ("text", 'import std.console { print };\nvoid main() { print(" 42 ".trim().parseInt64()); }',
         'void main() { "abc".count(); }', "42"),
    ]
    for label, binary in (("reference", ref), ("candidate", tool)):
        root = out / label
        root.mkdir()
        item = report[label] = identity(binary, root)
        print(label, item, flush=True)
        for name, body, bad, expected in cases:
            folder = root / name
            folder.mkdir()
            source, generated, exe = (folder / f for f in ("main.meo", "program.c", "app.exe"))
            source.write_text(body, encoding="utf8")
            emit = [binary, "--emit-c", source, generated]
            ms, peak = measure(emit)
            before = digest(generated)
            _, link = run([*cc, generated, "-lm", "-o", exe], folder)
            result, runtime = run([exe], folder)
            check(result.stdout.strip() == expected and not result.stderr, result)
            counter = folder / "count.exe"
            run([*probe, "-I", folder, src / "tests/fixtures/allocation_probe.c",
                 "-lm", "-o", counter], folder)
            counted = ledger(counter, folder, expected, ["count"])
            source.rename(folder / "accepted.meo")
            source.write_text(body.splitlines()[0] + "\n" + bad, encoding="utf8")
            rejected, _ = run(emit, folder, 1)
            check("main.meo:2:" in rejected.stderr and before == digest(generated), rejected)
            diagnostic = rejected.stderr.replace(str(source), "main.meo").strip()
            source.rename(folder / "rejected.meo")
            item[name] = dict(emit_ms=ms, peak_KiB=peak, link_ms=link, run_ms=runtime,
                              c_bytes=generated.stat().st_size, exe_bytes=exe.stat().st_size,
                              sha256=before, output=result.stdout, diagnostic=diagnostic, **counted)
            if label == "candidate":
                for key in ("output", "diagnostic"):
                    check(item[name][key] == report["reference"][name][key], (name, key, item[name]))
            print(name, item[name], flush=True)
    report["arena"] = compiler_check(src, out, probe)
    print(report["arena"])
    (out / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")


if __name__ == "__main__":
    main()
