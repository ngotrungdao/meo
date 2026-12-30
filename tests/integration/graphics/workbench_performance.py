"""Compare one bounded workbench scene in Meo and C using the same desktop adapters."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import platform
import shutil
import statistics
import subprocess
import tempfile
import threading
import time

from tests.integration.graphics.workbench import APPLE, WINDOWS, LIB, FIX, FEATURES, deploy, environment, run, toolchain


def sample(app, exe, env):
    start = time.perf_counter_ns()
    with subprocess.Popen([exe], cwd=app, env=env, stdout=subprocess.PIPE,
                          stderr=subprocess.PIPE) as child:
        timer = threading.Timer(30, child.kill)
        timer.start()
        try:
            marker = child.stdout.readline().strip()
            startup = time.perf_counter_ns() - start
            stdout, stderr = child.communicate()
        finally:
            timer.cancel()
            timer.join()
    if child.returncode or marker != b"ready" or stderr:
        raise RuntimeError((exe, marker, stdout, stderr))
    first, response, idle, cpu, *frames, peak = map(int, stdout.splitlines())
    if len(frames) != 30 or min(first, response, peak, *frames) <= 0 or idle < 10**9 or cpu < 0:
        raise RuntimeError(stdout)
    return dict(startup_ns=startup, first_ns=first, response_ns=response,
                frames_ns=frames, idle_ns=idle, cpu_ns=cpu, peak_bytes=peak)


def summary(samples):
    frames = sorted(t for s in samples for t in s["frames_ns"])
    result = {k + "_ms": statistics.median(s[k + "_ns"] for s in samples) / 1e6
              for k in ("startup", "first", "response")}
    result.update(median_ms=statistics.median(frames)/1e6,
                  p95_ms=frames[(len(frames)*95-1)//100]/1e6,
                  idle_percent=100*sum(s["cpu_ns"] for s in samples)/sum(s["idle_ns"] for s in samples),
                  peak_bytes=max(s["peak_bytes"] for s in samples))
    return result


def measure(compiler, vendor, work, desktop):
    run(work, compiler, "create", "cli", "bench")
    app = work / "bench"
    shutil.copytree(vendor, work / "vendor")
    with (app / "meo.toml").open("a") as out:
        out.write('\n[dependencies]\n')
        for name in ("nuklear_sdl", "sdl", "nuklear"):
            out.write(f'{name} = {{ path = "../vendor/{name}" }}\n')
        out.write('\n[native]\nsource = "metrics.c"\nheaders = ["metrics.h"]\n')
    for name in ("metrics.c", "metrics.h"):
        shutil.copyfile(TESTS / "integration/graphics/sdl" / name, app / name)
    shutil.copyfile(FIX / "performance.meo", app / "src/bench/main.meo")
    run(app, compiler, "build")
    meo = app / "build" / ("bench" + compiler.suffix)
    ref = meo.with_name("reference" + compiler.suffix)
    sdl = work / "vendor/sdl"
    ui = work / "vendor/nuklear/native"
    lib = sdl / "sdk" / LIB
    deploy(meo.parent, lib)
    cc = toolchain(compiler) if WINDOWS else ["/usr/bin/clang"]
    adapter = lib.with_name("libmeosdl.dylib") if APPLE else sdl / "native/bridge.c"
    run(app, *cc, "-O0", "-I", app, "-I", sdl / "native", "-I", sdl / "sdk/include",
        "-I", ui, *FEATURES, FIX / "reference.c", ui / "ui.c", app / "metrics.c",
        adapter, lib, "-lm", "-o", ref)
    env = environment(lib, desktop)
    report = dict(system=platform.system(), machine=platform.machine(), release=platform.release(),
                  video=env["SDL_VIDEO_DRIVER"], scene="Tracked 320x240 software SDL 3.4.22 Nuklear 4.13.4",
                  shared_bytes=lib.stat().st_size + (adapter.stat().st_size if APPLE else 0))
    programs = [("Meo", meo), ("C", ref)]
    for name, exe in programs:
        report[name] = dict(executable_bytes=exe.stat().st_size, samples=[])
    for i in range(3):
        for name, exe in programs[::1 if i%2 == 0 else -1]:
            report[name]["samples"].append(sample(app, exe, env))
    for name, exe in programs:
        report[name]["results"] = summary(report[name]["samples"])
        print(name, exe.stat().st_size, report[name]["results"])
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--vendor", required=True, type=Path)
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="gui performance ") as tmp:
        report = measure(args.compiler.resolve(), args.vendor.resolve(), Path(tmp).resolve(), args.desktop)
    if args.out:
        with args.out.open("x", encoding="utf8") as out:
            json.dump(report, out, indent=2)
            out.write("\n")
