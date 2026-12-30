"""End-to-end desktop tests for the independent Nuklear and SDL adapters."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.integration.graphics.sdl import WINDOWS, APPLE, LIB, ROOT, deploy, toolchain
from tests.integration.graphics.nuklear import run as checked

FIX = ROOT / "tests/integration/graphics/workbench"
APP = ROOT / "applications/workbench"
SOURCE = APP / "src/workbench"
FEATURES = ["-DNK_INCLUDE_FIXED_TYPES=1", "-DNK_INCLUDE_VERTEX_BUFFER_OUTPUT=1",
            "-DNK_UINT_DRAW_INDEX=1"]


def run(cwd, *args, env=None):
    p = subprocess.run(args, cwd=cwd, env=env, text=True, capture_output=True, timeout=180)
    if p.returncode or re.search(r"ALARM|Sanitizer|runtime error:", p.stderr):
        raise RuntimeError(f"{args}: {p.returncode}\n{p.stdout}\n{p.stderr[:3000]}")
    return p.stdout.strip()


def environment(lib, desktop=False):
    driver = ("windows" if WINDOWS else "cocoa" if APPLE else "x11") if desktop else "dummy"
    env = dict(os.environ, SDL_VIDEO_DRIVER=driver, SDL_RENDER_VSYNC="0")
    if sys.platform == "linux":
        env["LD_LIBRARY_PATH"] = str(lib.parent)
    return env


def ledger(work, compiler, vendor, sweep, starter=None):
    sdl, ui = vendor / "sdl", vendor / "nuklear"
    lib = sdl / "sdk" / LIB
    env = environment(lib)
    deploy(work, lib)
    cc = [*toolchain(compiler), "-I", sdl / "native", "-I", sdl / "sdk/include",
          "-I", ui / "native", "-DMSDL_TRACK_PROJECT", FIX / "checks.c"]
    pixels = work / ("pixels" + compiler.suffix)
    run(work, *cc, lib, "-lm", "-o", pixels)
    if run(work, pixels, env=env) != "pixels OK":
        raise RuntimeError("reference pixels")
    print("PASS reference pixels, 2x clipping, state restoration and invalid geometry", flush=True)
    # The raw ledger accepts one module. Flatten only package qualifiers and
    # rename the private helpers shared by the two independent modules.
    parts = ["import std.text;"]
    for path in [sdl / "src/sdl/api.meo", ui / "src/nuklear/bindings.meo",
                 ui / "src/nuklear/api.meo", vendor / "nuklear_sdl/src/nuklear_sdl/session.meo",
                 starter or FIX / "ledger.meo"]:
        body = re.sub(r"^(module |import )[^;]+;\n", "", path.read_text(encoding="utf8"), flags=re.M)
        if path.parent.name == "sdl":
            body = re.sub(r"\b_(flag|check|checked)\b", r"_sdl_\1", body)
        if path == starter:
            # The tracked executable uses argv for allocation injection.
            # Run the real project's one-frame entry with ledgers installed.
            body = body[:body.index("void main()")] + """
extern "C" void msdl_track();
extern "C" void mn_track();
extern "C" void gui_empty();
void main() {
    unsafe { msdl_track(); mn_track(); }
    runCounter(true);
    unsafe { gui_empty(); }
}
"""
        parts.append(re.sub(r"\b(sdl|ui|gui)\.", "", body))
    source = work / "ledger.meo"
    source.write_text("\n".join(parts), encoding="utf8")
    header = work / "tracked.h"
    header.write_text((sdl / "native/bridge.h").read_text() + "\n" +
                      (ui / "native/ui.h").read_text() + """
int SDL_GetVersion(void);
void msdl_track(void);
void mn_track(void);
void gui_fault(int64_t);
void gui_live(int64_t);
void gui_empty(void);
int64_t gui_presented(void);
void gui_mark(int64_t);
""")
    run(work, compiler, "--emit-c", "--c-header", header, source, work / "program.c")
    exe = work / ("tracked" + compiler.suffix)
    run(work, *cc, *FEATURES, "-I", work, "-I", compiler.parent / "stdlib",
        "-DMN_TRACK", "-DGUI_TRACK", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
        "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE",
        FIX / "managed.c", TESTS / "integration/graphics/nuklear/probe.c", lib, "-lm", "-o", exe)

    def probe(*args):
        sample_env = dict(env)
        sample_env.pop("MEO_GUI_REFERENCE", None)
        if starter is None and args == ("count",):
            sample_env["MEO_GUI_REFERENCE"] = "1"
        p = subprocess.run([exe, *args], cwd=work, text=True, capture_output=True, env=sample_env, timeout=30)
        if (p.returncode not in (0, 1) or (len(args) < 2 and p.returncode)
                or (p.returncode and not re.search(
                    r"^MEO .*?(allocation failed|weak handle acquisition failed|exception storage failed|OutOfMemoryException)",
                    p.stderr, re.M))
                or p.stderr.count("native final 0") != 2 or not re.search(r"peak \d+ final 0", p.stderr)
                or "Sanitizer" in p.stderr or "runtime error:" in p.stderr):
            raise RuntimeError((args, p.returncode, p.stderr))
        return p.stderr

    report = probe("count")
    print(report.strip(), flush=True)
    if starter is None:
        if (work / "panel.png").read_bytes() != (FIX / "panel.png").read_bytes():
            raise RuntimeError("first successful frame differs from the software reference")
        print("PASS complete reference frame", flush=True)
    attempts = int(re.search(r"allocation attempts (\d+)", report)[1])
    if not 1 <= attempts <= 500:
        raise RuntimeError(report)
    if sweep:
        for n in range(1, attempts + 1):
            for mode in ("once", "repeat"):
                probe(str(n), mode)
        probe()
        print("PASS", attempts * 2, "allocation failures, zero final bytes and clean retry", flush=True)


def project(work, compiler, vendor, desktop):
    run(work, compiler, "create", "cli", "workbench")
    app = work / "workbench"
    shutil.copytree(vendor, app / "vendor")
    shutil.copyfile(APP / "meo.toml", app / "meo.toml")
    shutil.copyfile(APP / "sample.txt", app / "sample.txt")
    src = app / "src/workbench"
    lib = app / "vendor/sdl/sdk" / LIB
    env = environment(lib)
    exe = app / "build" / ("workbench" + compiler.suffix)
    for name, expected in (("counter", "counter OK"), ("traversal", "traversal OK"),
                           ("replay", "replay OK")):
        if name == "replay":
            shutil.copyfile(SOURCE / "view.meo", src / "view.meo")
        shutil.copyfile(FIX / (name + ".meo"), src / "main.meo")
        run(app, compiler, "build")
        deploy(exe.parent, lib)
        if run(app, compiler, "run", env=env) != expected:
            raise RuntimeError(name)
        run(app, compiler, "build", "--debug")
        debug = exe.parent / "debug"
        deploy(debug, lib)
        if run(app, debug / exe.name, env=env) != expected:
            raise RuntimeError("debug " + name)
        print("PASS release and debug", name, flush=True)
    previous = exe.read_bytes()
    code = src / "main.meo"
    code.write_text(code.read_text(encoding="utf8") + "\nvoid bad() { missingWidget(); }\n",
                    encoding="utf8")
    error = checked(app, compiler, "build", reject=True)
    if "missingWidget" not in error or exe.read_bytes() != previous or run(app, exe, env=env) != "replay OK":
        raise RuntimeError(error)
    print("PASS previous working executable survived rejection", flush=True)
    shutil.copyfile(SOURCE / "main.meo", code)
    run(app, compiler, "build")
    if run(app, compiler, "run", "--", "--demo", env=env) != "workbench closed":
        raise RuntimeError("demo did not close")
    print("PASS dummy workbench", flush=True)
    if desktop:
        native = environment(lib, True)
        if run(app, exe, "--demo", env=native) != "workbench closed":
            raise RuntimeError("desktop demo")
        print("PASS visible workbench", native["SDL_VIDEO_DRIVER"], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--vendor", required=True, type=Path)
    parser.add_argument("--desktop", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="gui tests ") as tmp:
        work = Path(tmp).resolve()
        compiler = args.compiler.resolve()
        vendor = args.vendor.resolve()
        project(work, compiler, vendor, args.desktop)
        ledger(work, compiler, vendor, True)


if __name__ == "__main__":
    main()
