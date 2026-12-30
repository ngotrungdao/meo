"""Bounded Phase 25C.6.4 release measurements for the SDL lake scene."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import threading
import time

from tests.integration.graphics.sdl import APPLE, FIX, LIB, ROOT, WINDOWS, build_tracked, deploy, run

SCENE = ROOT / "applications/sdl_window/src/lake/scene.meo"
MAIN = FIX / "performance.meo"
HEADER = FIX / "metrics.h"


def parse(output):
    lines = output.splitlines()
    if len(lines) != 67 or lines[0] != "present":
        raise ValueError(f"unexpected lake output: {output[:500]}")
    wall, cpu, cycles, waits, events, *frames, peak = map(int, lines[1:])
    if (wall < 2_000_000_000 or cpu < 0 or not 0 <= events < waits <= 256
            or min(frames) <= 0 or peak <= 0 or (WINDOWS and cycles <= 0)):
        raise ValueError(f"invalid lake sample: {output[:500]}")
    return dict(idle_wall_ns=wall, idle_cpu_ns=cpu, windows_idle_cycles=cycles if WINDOWS else None,
                waits=waits, events=events,
                frame_ns=frames, peak_bytes=peak)


def sample(app, exe, env):
    # Observe the first completed presentation on the parent clock. Keep
    # stderr separate so diagnostics cannot block the marker or be mistaken for it.
    with tempfile.TemporaryFile() as errors:
        start = time.perf_counter_ns()
        with subprocess.Popen([exe], cwd=app, env=env, stdout=subprocess.PIPE,
                              stderr=errors) as child:
            timer = threading.Timer(30, child.kill)
            try:
                timer.start()
                first = child.stdout.readline()
                startup = time.perf_counter_ns() - start
                output = (first + child.stdout.read()).decode("utf8")
                status = child.wait()
            finally:
                timer.cancel()
                if timer.ident is not None:
                    timer.join()
                if child.poll() is None:
                    child.kill()
                    child.wait()
        errors.seek(0)
        detail = errors.read().decode("utf8", errors="replace")
        if status or detail:
            raise RuntimeError((exe, status, output, detail))
    return dict(startup_ns=startup, **parse(output))


def summary(samples):
    frames = sorted(ns for s in samples for ns in s["frame_ns"])
    return dict(startup_ms=statistics.median(s["startup_ns"] for s in samples) / 1e6,
                idle_cpu_percent=100 * sum(s["idle_cpu_ns"] for s in samples)
                / sum(s["idle_wall_ns"] for s in samples),
                frame_median_ms=statistics.median(frames) / 1e6,
                frame_p95_ms=frames[(95 * len(frames) - 1) // 100] / 1e6,
                peak_bytes=max(s["peak_bytes"] for s in samples))


def check_cleanup(compiler, work, pkg, lib, env):
    # The low-level allocation probe accepts a single module. Use the exact
    # same scene and workload, bringing the package declarations into scope.
    deploy(work, lib)
    header = work / "tracked.h"
    header.write_text((pkg / "native/bridge.h").read_text() +
                      "\nint SDL_GetVersion(void);\nvoid msdl_track(void);\n" +
                      HEADER.read_text(encoding="utf8"), encoding="utf8")
    api = (pkg / "src/sdl/api.meo").read_text(encoding="utf8").removeprefix("module sdl;")
    bodies = []
    for path in (SCENE, MAIN):
        body = path.read_text(encoding="utf8")
        body = re.sub(r"^(module lake|import [^;]+);\n", "", body, flags=re.M)
        bodies.append(re.sub(r"\bsdl\.", "", body))
    source = work / "measured.meo"
    source.write_text('import std.math;\nimport std.console { print };\n' + api +
                      '\nextern "C" void msdl_track();\n' + bodies[0] +
                      bodies[1].replace("void main() {", "void main() { unsafe { msdl_track(); }"),
                      encoding="utf8")
    exe = build_tracked(compiler, work, pkg, lib, source, header, FIX / "metrics.c")
    result = subprocess.run([exe], cwd=work, env=env, text=True, capture_output=True, timeout=45)
    peak = re.search(r"^peak (\d+) final 0$", result.stderr, re.M)
    if (result.returncode or not peak or "native final 0" not in result.stderr
            or "Sanitizer" in result.stderr or "runtime error:" in result.stderr):
        raise RuntimeError((result.returncode, result.stdout, result.stderr))
    parse(result.stdout)
    return dict(meo_peak_bytes=int(peak[1]), meo_final_bytes=0, native_final=0)


def benchmark(compiler, package, work, desktop):
    run(work, compiler, "create", "cli", "lake")
    app = work / "lake"
    pkg = work / "sdl"
    shutil.copytree(package, pkg)
    lib = pkg / "sdk" / LIB
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write('\n[dependencies]\nsdl = { path = "../sdl" }\n'
                       '\n[native]\nsource = "metrics.c"\nheaders = ["metrics.h"]\n')
    shutil.copyfile(HEADER, app / "metrics.h")
    shutil.copyfile(FIX / "metrics.c", app / "metrics.c")
    shutil.copyfile(MAIN, app / "src/lake/main.meo")
    shutil.copyfile(SCENE, app / "src/lake/scene.meo")
    run(app, compiler, "build")
    exe = app / "build" / ("lake" + compiler.suffix)
    deploy(exe.parent, lib)
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy", SDL_RENDER_VSYNC="0")
    if sys.platform == "linux":
        env["LD_LIBRARY_PATH"] = str(lib.parent)
    # Exercise the real project path once. Only direct launches of the
    # resulting published executable contribute to the timing report.
    parse(run(app, compiler, "run", env=env))
    tracked = check_cleanup(compiler, work, pkg, lib, env)
    print("PASS CLI build/run and diagnostic scene", tracked, flush=True)
    libraries = [lib, lib.with_name("libmeosdl.dylib")] if APPLE else [lib]
    report = dict(host=platform.system(), release=platform.release(), machine=platform.machine(),
                  renderer="SDL 3.4.22 software", pixels=[800, 448], profile="release",
                  scene_sha256=hashlib.sha256(SCENE.read_text(encoding="utf8").encode()).hexdigest(),
                  executable_bytes=exe.stat().st_size,
                  library_bytes={p.name: p.stat().st_size for p in libraries},
                  dummy_cleanup=tracked, drivers={})
    drivers = ["dummy"]
    if desktop:
        drivers.append("windows" if WINDOWS else "cocoa" if APPLE else "x11")
    for driver in drivers:
        samples = [sample(app, exe, dict(env, SDL_VIDEO_DRIVER=driver)) for _ in range(3)]
        metrics = summary(samples)
        if WINDOWS:
            metrics["idle_cycles_per_second"] = (sum(s["windows_idle_cycles"] for s in samples)
                                                 * 1e9 / sum(s["idle_wall_ns"] for s in samples))
        report["drivers"][driver] = dict(summary=metrics, samples=samples)
        print("PASS", driver, metrics, flush=True)
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler", type=Path, required=True)
    p.add_argument("--package", type=Path, required=True)
    p.add_argument("--desktop", action="store_true", help="also show three bounded desktop runs")
    p.add_argument("--out", type=Path, help="write all measurements to a new JSON file")
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="lake performance ") as tmp:
        report = benchmark(args.compiler.resolve(), args.package.resolve(), Path(tmp).resolve(), args.desktop)
    print("Release bytes", report["executable_bytes"], report["library_bytes"])
    if args.out:
        with args.out.open("x", encoding="utf8") as stream:
            json.dump(report, stream, indent=2)
            stream.write("\n")


if __name__ == "__main__":
    main()
