"""Check the offline GUI kit in fresh projects without the package author tools."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from zipfile import ZipFile

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.integration.graphics.sdl import LIB
from tests.integration.graphics.workbench import ledger


def run(cwd, *args, error=None):
    result = subprocess.run(args, cwd=cwd, capture_output=True, text=True, timeout=240)
    if (bool(result.returncode) != bool(error) or (error and error not in result.stderr)
            or any(word in result.stderr for word in ("ALARM", "Sanitizer", "runtime error:"))):
        raise RuntimeError(f"{args}: {result.returncode}\n{result.stdout}\n{result.stderr[:3000]}")
    return result.stdout.strip()


def debug(app, driver, source):
    line = next(i for i, text in enumerate(source.read_text().splitlines(), 1)
                if "s_app.theme(" in text)
    print("LLDB DAP", run(app, driver, "debug", "--adapter-path"), flush=True)
    log = app.parent / "dap.log"
    dap = Dap([str(driver), "debug", "--dap", "--", "--demo"], app, log)

    def reply(seq):
        response = dap.response(seq, timeout=150)
        if not response.get("success"):
            raise RuntimeError(response)
        return response.get("body", {})

    try:
        reply(dap.send("initialize", {"adapterID": "lldb", "clientID": "meo-gui",
                                     "linesStartAt1": True, "columnsStartAt1": True,
                                     "pathFormat": "path", "supportsConfigurationDoneRequest": True}))
        launch = dap.send("launch", {})
        dap.event("initialized", timeout=150)
        points = reply(dap.send("setBreakpoints", {"source": {"path": str(source)},
                                                   "breakpoints": [{"line": line}]}))
        if not points["breakpoints"][0]["verified"]:
            raise RuntimeError(points)
        reply(dap.send("configurationDone", {}))
        reply(launch)
        thread = dap.event("stopped", timeout=60)["body"]["threadId"]
        frame = reply(dap.send("stackTrace", {"threadId": thread, "levels": 1}))["stackFrames"][0]
        if Path(frame["source"]["path"]).resolve() != source or frame["line"] != line:
            raise RuntimeError(frame)
        reply(dap.send("continue", {"threadId": thread}))
        if dap.event("exited", timeout=60)["body"]["exitCode"] != 0:
            raise RuntimeError("debug launch did not exit cleanly")
        reply(dap.send("disconnect", {}))
        if dap.process.wait(timeout=30):
            raise RuntimeError("debug session failed")
    finally:
        dap.close()
        diagnostics = log.read_text(errors="replace")
        if diagnostics:
            print(diagnostics[-1200:], file=sys.stderr)
        if "ALARM" in diagnostics:
            raise RuntimeError("debugger alarm")
    print("PASS Meo breakpoint, continue and exit", flush=True)


def test(work, compiler, archive, debugger):
    kit = work / "GUI starter.pyz"
    shutil.copyfile(archive, kit)
    cmd = [sys.executable, "-B", kit, "--compiler", compiler]
    app = work / "tally"
    # Creation calls meo create cli tally in private staging.
    run(work, *cmd, "create", "tally")
    src = app / "src/tally/main.meo"
    if not src.read_text().startswith("module tally;"):
        raise RuntimeError("wrong module")
    # The starter's 400 px window gives the help label 350 px before
    # padding. The 16 px bitmap font advances 12 px per scalar.
    hints = re.findall(r'w_ui\?\.label\("([^"]+)"\)', src.read_text())
    if len(hints) != 1 or len(hints[0]) * 12 > 340:
        raise RuntimeError("missing or clipped keyboard hint in counter")
    run(work, *cmd, "create", "tally", error="existing files were preserved")
    run(work, *cmd, "create", "../bad", error="single project name")
    run(app, compiler, "check")
    run(app, compiler, "build")
    binary = app / "build" / ("tally" + compiler.suffix)
    runtime = app / "vendor/sdl/sdk" / LIB
    driver = app / "gui.sh" if sys.platform == "linux" else compiler
    if run(app, driver, "run", "--", "--demo") != "counter ready":
        raise RuntimeError("missing first frame")
    run(app, compiler, "build", "--debug")
    debug_exe = binary.parent / "debug" / binary.name
    if sys.platform != "linux":
        if run(work, debug_exe, "--demo") != "counter ready":
            raise RuntimeError("debug executable failed")
        sidecar = debug_exe.parent / LIB
        sidecar.unlink()
        run(app, *cmd, "restore")
        if sidecar.read_bytes() != runtime.read_bytes():
            raise RuntimeError("debug runtime was not restored")
        sidecar.write_bytes(b"stale")
        run(app, *cmd, "restore", error="stale runtime")
        if sidecar.read_bytes() != b"stale":
            raise RuntimeError("stale file overwritten")
        sidecar.unlink()
        run(app, *cmd, "restore")
    print("PASS fresh create, check, release, run, debug build and runtime placement", flush=True)
    if debugger:
        debug(app, driver, src)
    else:
        print("SKIP interactive DAP", flush=True)

    release = work / "Release folder"
    run(app, *cmd, "deploy", release)
    moved = release.rename(work / "Moved build")
    launch = moved / ("start.sh" if sys.platform == "linux" else binary.name)
    if run(work, launch, "--demo") != "counter ready":
        raise RuntimeError("deployed app failed")
    for notice in ("LICENSE", "LICENSE.txt", "nuklear.h"):
        if not (moved / "notices" / notice).stat().st_size:
            raise RuntimeError(notice)
    print("PASS relocated executable, shared libraries and notices", flush=True)

    previous = binary.read_bytes()
    deployed = (moved / binary.name).read_bytes()
    run(app, *cmd, "deploy", moved, error="existing files were preserved")
    original = src.read_bytes()
    src.write_bytes(original + b"\nvoid broken() { missingControl(); }\n")
    run(app, *cmd, "deploy", release, error="missingControl")
    src.write_bytes(original)
    old = runtime.rename(runtime.with_name("saved"))
    run(app, *cmd, "deploy", release, error=LIB)
    old.rename(runtime)
    dep = app / "vendor/nuklear_sdl/meo.toml"
    contents = dep.read_bytes()
    dep.write_bytes(contents + b"\n")
    run(app, *cmd, "deploy", release, error="stale project input")
    dep.write_bytes(contents)
    lock = app / "gui.lock"
    contents = lock.read_bytes()
    lock.write_bytes(b"stale")
    run(app, *cmd, "deploy", release, error="kit mismatch")
    lock.write_bytes(contents)
    for stale in (False, True):
        damaged = work / "incomplete.pyz"
        with ZipFile(kit) as valid, ZipFile(damaged, "w") as bad:
            for name in valid.namelist():
                if not stale and name == "vendor/sdl/sdk/" + LIB:
                    continue
                data = valid.read(name)
                if stale and name == "kit.json":
                    data = json.dumps(dict(json.loads(data), version="old"))
                bad.writestr(name, data)
        run(work, sys.executable, "-B", damaged, "--compiler", compiler,
            "create", "upgrade", error="expected GUI kit" if stale else LIB)
    if ((work / "upgrade").exists() or release.exists() or previous != binary.read_bytes()
            or deployed != (moved / binary.name).read_bytes() or run(work, launch, "--demo") != "counter ready"):
        raise RuntimeError("failed upgrade changed prior artifacts")
    print("PASS rejected changes, missing runtime, stale kit and preserved project and release", flush=True)
    ledger(work, compiler, app / "vendor", True, starter=src)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--kit", type=Path, required=True)
    parser.add_argument("--debugger", action="store_true")
    args = parser.parse_args()
    os.environ["MEO"] = str(args.compiler.resolve())
    os.environ["SDL_VIDEO_DRIVER"] = "dummy"
    os.environ.pop("LD_LIBRARY_PATH", None)
    with tempfile.TemporaryDirectory(prefix="Meo GUI projects ") as temp:
        test(Path(temp).resolve(), args.compiler.resolve(), args.kit.resolve(), args.debugger)
