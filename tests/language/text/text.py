"""Offline desktop OpenType, bidi and optional SDL presentation regression."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile

from meow.tests.integration.graphics.sdl import ROOT, LIB, deploy, toolchain
from meow.tests.integration.graphics.nuklear import run
from meow.tests.integration.graphics.workbench import environment, run as run_ui

FIX = ROOT / "tests/language/text/text"
PACKAGE = ROOT / "meow/packages/typography"
FONTS = ("perf/fonts/Amiri-Regular.ttf", "test/api/fonts/SourceSansPro-Regular.otf",
         "test/shape/data/text-rendering-tests/fonts/NotoSansKannada-Regular.ttf")


def project(work, compiler, cache, pkg, vendor, prepared):
    stage = [sys.executable, "-B", PACKAGE / "prepare.py", "--compiler", compiler, "--cache"]
    wrong = work / "wrong"
    wrong.mkdir()
    (wrong / "harfbuzz-15.2.0.tar.gz").write_bytes(b"wrong")
    if "expected pinned" not in run(work, *stage, wrong, pkg, reject=True) or pkg.exists():
        raise RuntimeError("pin rejection failed")
    if prepared:
        shutil.copytree(prepared, pkg)
    else:
        print(run(work, *stage, cache, pkg), flush=True)
    run(work, compiler, "create", "cli", "lettering")
    app = work / "lettering"
    with tarfile.open(cache / "harfbuzz-15.2.0.tar.gz", "r:gz") as archive:
        for name in FONTS:
            with archive.extractfile("harfbuzz-15.2.0/" + name) as stream:
                (app / Path(name).name).write_bytes(stream.read())
    manifest = app / "meo.toml"
    with manifest.open("a") as out:
        out.write('\n[dependencies]\ntypography = { path = "../typography" }\n')
    main = app / "src/lettering/main.meo"
    exe = app / "build" / ("lettering" + compiler.suffix)
    debug = exe.parent / "debug" / exe.name
    if sys.platform == "darwin":
        for folder in (exe.parent, debug.parent):
            folder.mkdir(parents=True, exist_ok=True)
            shutil.copy2(pkg / "sdk/libmeotext.dylib", folder)
    shutil.copyfile(FIX / "main.meo", main)
    run(app, compiler, "check")
    run(app, compiler, "build")
    run(app, compiler, "build", "--debug")
    if run(app, compiler, "run") != "typography OK" or run(app, debug) != "typography OK":
        raise RuntimeError("text output")
    previous = exe.read_bytes()
    main.write_text("module lettering;\nvoid main() { missing(); }\n")
    error = run(app, compiler, "build", reject=True)
    if ("missing" not in error or "main.meo" not in error or previous != exe.read_bytes()
            or run(app, exe) != "typography OK"):
        raise RuntimeError(error)
    print("PASS TTF, OTF, Arabic, Kannada, bidi, rollback, stale lines, debug and release", flush=True)
    if vendor:
        with manifest.open("a") as out:
            for name in ("nuklear", "sdl", "nuklear_sdl"):
                shutil.copytree(vendor / name, work / name)
                out.write(f'{name} = {{ path = "../{name}" }}\n')
        shutil.copyfile(FIX / "label.meo", main)
        lib = work / "sdl/sdk" / LIB
        deploy(exe.parent, lib)
        run(app, compiler, "build")
        if run_ui(app, compiler, "run", env=environment(lib)) != "caption OK":
            raise RuntimeError("shaped label")
        print("PASS shaped label via Nuklear + SDL", flush=True)
        shutil.copyfile(ROOT / "meow/applications/lettering/src/lettering/main.meo", main)
        deploy(debug.parent, lib)
        args = ("SourceSansPro-Regular.otf", "Amiri-Regular.ttf", "--demo")
        run(app, compiler, "build")
        run(app, compiler, "build", "--debug")
        if (run_ui(app, compiler, "run", "--", *args, env=environment(lib)) != "composer closed"
                or run_ui(app, debug, *args, env=environment(lib)) != "composer closed"):
            raise RuntimeError("composer")
        print("PASS widget font, preedit, commit, clipboard, undo and redo in release and debug", flush=True)
    else:
        print("SKIP SDL presentation (supply --vendor)", flush=True)
    shutil.copyfile(app / "Amiri-Regular.ttf", work / "Amiri-Regular.ttf")


def ledger(work, compiler, pkg):
    source = work / "lifetime.meo"
    api = (pkg / "src/typography/api.meo").read_text(encoding="utf8")
    source.write_text(api.removeprefix("module typography;") + "\n" +
                      (FIX / "lifetime.meo").read_text(encoding="utf8"), encoding="utf8")
    header = work / "test.h"
    header.write_text((pkg / "native/line.h").read_text() +
                      "\nvoid mf_track(void);\nvoid mf_deny(void);\nint64_t mf_read(void *, int64_t);\n")
    run(work, compiler, "--emit-c", "--c-header", header, source, work / "program.c")
    exe = work / ("tracked" + compiler.suffix)
    run(work, *toolchain(compiler), "-I", pkg / "native", "-I", pkg / "sdk", "-I", work,
        "-I", compiler.parent / "stdlib", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
        "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE",
        FIX / "probe.c", TESTS / "memory/allocations/providers/allocation_probe.c", pkg / "sdk/render.a", "-lm", "-o", exe)

    def probe(*args):
        p = subprocess.run([exe, *args], cwd=work, capture_output=True, text=True, timeout=20)
        if (p.returncode not in (0, 1) or (len(args) < 2 and p.returncode)
                or (p.returncode and not re.search(
                    r"^MEO .*?(allocation failed|weak handle acquisition failed|exception storage failed|OutOfMemoryException)",
                    p.stderr, re.M))
                or "native final 0" not in p.stderr or not re.search(r"peak \d+ final 0", p.stderr)
                or "Sanitizer" in p.stderr or "runtime error:" in p.stderr):
            raise RuntimeError((args, p.returncode, p.stderr))
        return p.stderr

    report = probe("count")
    attempts = int(re.search(r"allocation attempts (\d+)", report)[1])
    if not 1 <= attempts <= 200:
        raise RuntimeError(report)
    for n in range(1, attempts + 1):
        for mode in ("once", "repeat"):
            probe(str(n), mode)
    print(report.strip(), flush=True)
    print("PASS managed failures, native owner and layout denial", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    parser.add_argument("--vendor", type=Path)
    parser.add_argument("--prepared", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp).resolve()
        pkg = work / "typography"
        project(work, args.compiler.resolve(), args.cache.resolve(), pkg, args.vendor, args.prepared)
        ledger(work, args.compiler.resolve(), pkg)
