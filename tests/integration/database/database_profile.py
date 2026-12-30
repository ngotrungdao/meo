"""Measure one fresh release child per offline application, after building it."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import signal
import subprocess
import sys
import tempfile
import time

from tests.stdlib.packages.installed_packages_baseline import peak_bytes
from tests.integration.graphics.sdl import APPLE, LIB, WINDOWS
from tests.integration.graphics.nuklear import run
from tests.integration.graphics.workbench import environment
from tests.integration.database.database_data import create


def measure(app, compiler, args, expected, env):
    exe = app / "build" / (app.name + compiler.suffix)
    run(app, compiler, "build")
    command = [exe, *args]
    linux = sys.platform == "linux"
    if linux:
        # wait4 on a direct child can include the Python image before exec.
        # Have a small native process launch and account for the program.
        usage_file = app / "peak-kib.txt"
        command = ["/usr/bin/time", "-f", "%M", "-o", usage_file, *command]
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        start = time.perf_counter_ns()
        with subprocess.Popen(command, cwd=app, env=env, stdout=out, stderr=err,
                              start_new_session=linux) as child:
            try:
                if WINDOWS:
                    child.wait(timeout=20)
                    elapsed = time.perf_counter_ns() - start
                    peak = peak_bytes(child)
                else:
                    deadline = time.monotonic() + 20
                    while True:
                        pid, status, usage = os.wait4(child.pid, os.WNOHANG)
                        if pid:
                            elapsed = time.perf_counter_ns() - start
                            child.returncode = os.waitstatus_to_exitcode(status)
                            peak = usage.ru_maxrss if APPLE else int(usage_file.read_text()) * 1024
                            break
                        if time.monotonic() >= deadline:
                            raise TimeoutError(app.name)
                        time.sleep(.0005)
            finally:
                if child.returncode is None:
                    if linux:
                        os.killpg(child.pid, signal.SIGKILL)
                    else:
                        child.kill()
                    child.wait()
        out.seek(0)
        err.seek(0)
        lines = out.read().decode().splitlines()
        errors = err.read()
        if (child.returncode or peak <= 0 or lines[:len(expected)] != expected or
                any(x in errors for x in (b"ALARM", b"Sanitizer", b"runtime error:", b"MEO "))):
            raise RuntimeError((app.name, child.returncode, lines, errors))
        print(f"{app.name} {elapsed/1e6:.3f} ms {peak} bytes peak {exe.stat().st_size} bytes executable",
              flush=True)


def profile(work, compiler, data, gui, kit):
    cases = [
        ("notebook", ["sample.db", "verify"], ["0 "]),  # count, separator, empty latest note
        ("numerical", ["weights.csv", "1", "0"], ["3.25"]),
        ("inference", ["weights.csv"], ["1.25", "3.25", "-0.5", "0.25"]),
        ("workbench", ["a.db", "b.db", "--demo"], ["database closed"]),
    ]
    for name, args, expected in cases:
        app = create(work, compiler, name, data, gui)
        env = environment(app / "vendor/sdl/sdk" / LIB) if name == "workbench" else None
        measure(app, compiler, args, expected, env)
    if kit:
        run(work, sys.executable, kit, "--compiler", compiler, "create", "counter")
        app = work / "counter"
        env = environment(app / "vendor/sdl/sdk" / LIB, desktop=True)
        measure(app, compiler, ["--demo"], ["counter ready"], env)
        print("PASS native display", env["SDL_VIDEO_DRIVER"], flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for option in ("compiler", "data", "gui"):
        p.add_argument("--" + option, type=Path, required=True)
    p.add_argument("--desktop-kit", type=Path, help="also show one frame of a native GUI starter")
    a = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="Meo release samples ") as folder:
        profile(Path(folder), a.compiler.resolve(), a.data.resolve(), a.gui.resolve(),
                a.desktop_kit.resolve() if a.desktop_kit else None)
