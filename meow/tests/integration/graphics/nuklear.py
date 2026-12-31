"""Verify the offline Nuklear package and headless backend on one desktop host."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[4] / "tests"

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
FIX = ROOT / "meow/tests/integration/graphics/nuklear"
PACKAGE = ROOT / "meow/packages/nuklear"
DEMO = ROOT / "meow/applications/nuklear_headless/src/panel/main.meo"


def run(cwd, *args, reject=False):
    p = subprocess.run(args, cwd=cwd, capture_output=True, text=True, timeout=150)
    if (bool(p.returncode) != reject or "ALARM" in p.stderr or
            "Sanitizer" in p.stderr or "runtime error:" in p.stderr):
        raise RuntimeError(f"{args}: {p.returncode}\n{p.stdout}\n{p.stderr[:2600]}")
    return p.stderr if reject else p.stdout.strip()


def projects(work, compiler, header, pkg):
    stage = [sys.executable, "-B", PACKAGE / "prepare.py", "--compiler", compiler]
    wrong = work / "changed.h"
    wrong.write_bytes(header.read_bytes() + b"\n")
    if "expected the pinned" not in run(work, *stage, wrong, pkg, reject=True) or pkg.exists():
        raise RuntimeError("pin mismatch did not stop staging")
    print(run(work, *stage, header, pkg), flush=True)
    run(work, compiler, "create", "cli", "panel")
    app = work / "panel"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[dependencies]\nnuklear = { path = "../nuklear" }\n')
    exe = app / "build" / ("panel" + compiler.suffix)
    for source, expected in ((DEMO, "panel OK"), (FIX / "interaction.meo", "interaction OK"),
                             (FIX / "appearance.meo", "appearance OK"),
                             (FIX / "consumer.meo", "checks OK")):
        shutil.copyfile(source, app / "src/panel/main.meo")
        run(app, compiler, "check")
        run(app, compiler, "build")
        if run(app, compiler, "run") != expected:
            raise RuntimeError(source)
        run(app, compiler, "build", "--debug")
        if run(app, exe.parent / "debug" / exe.name) != expected:
            raise RuntimeError("debug output differs")
        print("PASS build, link, run, debug", expected, flush=True)
    previous = exe.read_bytes()
    manifest = pkg / "meo.toml"
    original = manifest.read_text()
    manifest.write_text(original.replace("NK_UINT_DRAW_INDEX = 1", "NK_UINT_DRAW_INDEX = 0"))
    try:
        error = run(app, compiler, "build", reject=True)
        if ("Inconsistent Nuklear features" not in error or previous != exe.read_bytes()
                or run(app, exe) != "checks OK"):
            raise RuntimeError(error)
    finally:
        manifest.write_text(original)
    print("PASS rejected pin and feature changes, previous binary preserved", flush=True)


def ledger(work, compiler, pkg):
    if os.name == "nt":
        clang = compiler.parent / "llvm/bin/clang.exe"
        cc = [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(compiler.parent / "mingw"),
              "--ld-path=" + str(clang.with_name("ld.lld.exe")), "-rtlib=libgcc", "-static"]
    else:
        cc = ["/usr/bin/clang", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    cc += ["-I", pkg / "native", "-DNK_INCLUDE_FIXED_TYPES=1",
           "-DNK_INCLUDE_VERTEX_BUFFER_OUTPUT=1", "-DNK_UINT_DRAW_INDEX=1", FIX / "probe.c"]
    native = work / ("native" + compiler.suffix)
    run(work, *cc, "-lm", "-o", native)
    report = run(work, native)
    if not report.endswith("PASS native"):
        raise RuntimeError(report)
    print(report, flush=True)

    # Raw diagnostic build wraps the identical declarations and owner in the
    # runtime ledger. The native ledger also runs during fatal Meo exits.
    source = work / "lifetime.meo"
    parts = ["import std.text;"]
    for path in (pkg / "src/nuklear/bindings.meo", pkg / "src/nuklear/api.meo", FIX / "lifetime.meo"):
        body = path.read_text(encoding="utf8").removeprefix("module nuklear;")
        parts.append(body.replace("import std.text;", ""))
    source.write_text("\n".join(parts), encoding="utf8")
    header = work / "test.h"
    header.write_text((pkg / "native/ui.h").read_text() +
                      "\nvoid mn_track(void);\nint64_t mn_inject(void);\nvoid mn_retry(void);\n")
    run(work, compiler, "--emit-c", "--c-header", header, source, work / "program.c")
    exe = work / ("tracked" + compiler.suffix)
    run(work, *cc, "-I", work, "-I", compiler.parent / "stdlib", "-DMN_TRACK",
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
        "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE", TESTS / "memory/allocations/providers/allocation_probe.c",
        "-lm", "-o", exe)

    def probe(*args, native_site=0):
        env = os.environ.copy()
        env.pop("MEO_NUKLEAR_FAIL", None)
        if native_site:
            env["MEO_NUKLEAR_FAIL"] = str(native_site)
        p = subprocess.run([exe, *args], cwd=work, env=env, capture_output=True, text=True, timeout=20)
        if (p.returncode not in (0, 1) or (len(args) < 2 and p.returncode)
                or (p.returncode and not re.search(
                    r"^MEO .*?(allocation failed|weak handle acquisition failed|exception storage failed|OutOfMemoryException)",
                    p.stderr, re.M))
                or "native final 0" not in p.stderr or not re.search(r"peak \d+ final 0", p.stderr)
                or "Sanitizer" in p.stderr or "runtime error:" in p.stderr):
            raise RuntimeError((args, native_site, p.returncode, p.stderr))
        return p.stderr

    good = probe("count")
    print(good.strip(), flush=True)
    attempts = int(re.search(r"allocation attempts (\d+)", good)[1])
    # Caller-owned results include class instances and weak parameter handles.
    if not 1 <= attempts <= 256:
        raise RuntimeError(good)
    for n in range(1, attempts + 1):
        for mode in ("once", "repeat"):
            probe(str(n), mode)
    for i in range(1, 11):
        probe(native_site=i)
        probe(native_site=-i)
    probe()
    print("PASS", attempts * 2, "Meo failures, 16 direct native failures and 20 via Meo,"
          " zero final blocks and bytes, clean retry")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory(prefix="nuklear test ") as tmp:
        work = Path(tmp).resolve()
        pkg = work / "nuklear"
        projects(work, compiler, args.header.resolve(), pkg)
        ledger(work, compiler, pkg)


if __name__ == "__main__":
    main()
