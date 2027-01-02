"""Check live and already-exited leaders with a still-running descendant."""
import argparse
import os
from pathlib import Path
TESTS = Path(__file__).resolve().parents[2]
import subprocess as sp
import sys
import tempfile
import time


def lock(file):
    if os.name == "nt":
        import msvcrt
        msvcrt.locking(file.fileno(), msvcrt.LK_NBLCK, 1)
    else:
        import fcntl
        fcntl.flock(file, fcntl.LOCK_EX | fcntl.LOCK_NB)


def helper(mode):
    if mode == "leaf":
        with open("lease", "rb+") as lease:
            lock(lease)
            Path("ready").touch()
            time.sleep(20)
        return
    sp.Popen([sys.executable, __file__, "leaf"], stdin=sp.DEVNULL,
             stdout=sp.DEVNULL, stderr=sp.DEVNULL)
    for _ in range(500):
        if Path("ready").exists():
            print("ready", flush=True)
            if mode == "live":
                time.sleep(20)
            return
        time.sleep(.01)
    raise RuntimeError("leaf did not start")


SOURCE = """module app;
import std.process as p;
import std.console as io;
void main() {
    string modeValue = p.argumentOr(2, "");
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add(p.argumentOr(1, ""));
    argsOwner.add(modeValue);
    {
        own p.ChildProcess childOwner = new p.ChildProcess(p.argumentOr(0, ""), argsView);
        childOwner.wait(p.StreamReady.Stdout, 8000);
        if (modeValue == "exit") {
            childOwner.waitAsync(p.StreamReady.Exit, 8000);
            io.print(childOwner.exitCode());
            io.print(childOwner.exitCode());
        }
        io.print("ready");
        io.LineResult releaseValue = io.readLine();
    }
    io.print("released");
}
"""


def run(compiler, cc):
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        app = root / "app"
        app.mkdir()
        (app / "main.meo").write_text(SOURCE)
        program = root / "program.c"
        sp.run([compiler, "--emit-c", app / "main.meo", program], check=True)
        exe = root / ("tree.exe" if os.name == "nt" else "tree")
        sp.run([cc, "-std=c11", "-DMEO_RUNTIME_VALIDATE", program, "-o", exe], check=True)
        if os.name != "nt":
            probe = (TESTS / "stdlib/process/providers/process_reaper_probe.c")
            sp.run([cc, "-std=c11", "-I", root, probe, "-o", root / "reaper"], check=True)
            sp.run([root / "reaper"], timeout=5, check=True)
        for mode in ("live", "exit"):
            work = root / mode
            work.mkdir()
            lease = work / "lease"
            lease.write_bytes(b"x")
            with sp.Popen([exe, sys.executable, Path(__file__).resolve(), mode], cwd=work,
                          stdin=sp.PIPE, stdout=sp.PIPE, text=True) as parent:
                try:
                    if mode == "exit":
                        for _ in range(2):
                            assert parent.stdout.readline().strip() == "0"
                    assert parent.stdout.readline().strip() == "ready"
                    assert (work / "ready").exists()
                    with lease.open("rb+") as file:
                        try:
                            lock(file)
                        except OSError:
                            pass
                        else:
                            raise AssertionError("descendant exited before scope cleanup")
                    output, _ = parent.communicate("release\n", timeout=5)
                    assert parent.returncode == 0 and output.strip() == "released", output
                finally:
                    if parent.poll() is None:
                        parent.kill()
            for _ in range(200):
                with lease.open("rb+") as file:
                    try:
                        lock(file)
                        break
                    except OSError:
                        time.sleep(.01)
            else:
                raise AssertionError("descendant survived scope cleanup")
            print("PASS child tree cleanup", mode)


if __name__ == "__main__":
    if len(sys.argv) == 2:
        helper(sys.argv[1])
    else:
        parser = argparse.ArgumentParser()
        parser.add_argument("--compiler", required=True)
        parser.add_argument("--cc", required=True)
        run(**vars(parser.parse_args()))
