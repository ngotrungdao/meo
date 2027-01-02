"""Park more waits than the inline poll array can hold on one child."""
import argparse
import os
from pathlib import Path
import subprocess as sp
import sys
import tempfile
import threading


def emit(compiler, directory):
    app = directory / "app"
    app.mkdir(exist_ok=True)
    source = """
module app;
import std.process as p;
import std.console as io;

void main() {
    string pathValue = p.argumentOr(0, "");
    if (pathValue == "hold") {
        io.LineResult lineValue = io.readLine();
        return;
    }
    own List<string> argsOwner = new List<string>();
    weak List<string> argsView = &argsOwner;
    argsOwner.add("hold");
    own p.ChildProcess childOwner = new p.ChildProcess(pathValue, argsView);
    weak p.ChildProcess childView = &childOwner;
"""
    for i in range(80):
        source += f"    Task<void> wait{i} = async {{ childView?.waitAsync(p.StreamReady.Exit, -1); }};\n"
    source += """
    yield(100);
    io.print("parked");
    io.LineResult releaseValue = io.readLine();
    childOwner.closeStdin();
"""
    for i in range(80):
        source += f"    await wait{i};\n"
    (app / "main.meo").write_text(source + "    io.print(childOwner.exitCode());\n}\n")
    sp.run([compiler, "--emit-c", app / "main.meo", directory / "reactor.c"], check=True)


def parked_usage(pid):
    """Return native thread count and resident KiB for the waiting parent."""
    if os.name == "nt":
        values = sp.check_output(["powershell.exe", "-NoProfile", "-Command",
                                  f"$p=Get-Process -Id {pid}; $p.Threads.Count; $p.WorkingSet64"])
        count, size = map(int, values.split())
        return count, size // 1024
    if sys.platform == "darwin":
        count = len(sp.check_output(["ps", "-M", str(pid)]).splitlines()) - 1
        return count, int(sp.check_output(["ps", "-o", "rss=", "-p", str(pid)]))
    status = Path(f"/proc/{pid}/status").read_text().splitlines()
    fields = dict(line.split(":", 1) for line in status)
    return int(fields["Threads"]), int(fields["VmRSS"].split()[0])


def check(exe):
    with sp.Popen([exe, exe], stdin=sp.PIPE, stdout=sp.PIPE, text=True) as proc:
        timer = threading.Timer(20, proc.kill)
        timer.start()
        try:
            marker = proc.stdout.readline().strip()
            assert marker == "parked", marker
            count, resident = parked_usage(proc.pid)
            out, _ = proc.communicate("release\n", timeout=10)
            assert proc.returncode == 0 and out.strip() == "0", (proc.returncode, out)
            print(f"80 concurrent waits, {count} native threads, {resident} KiB resident")
            assert 0 < count < 40, count
        finally:
            timer.cancel()
            if proc.poll() is None:
                proc.kill()


def run(compiler, cc):
    with tempfile.TemporaryDirectory() as temp:
        directory = Path(temp)
        emit(compiler, directory)
        exe = directory / ("reactor.exe" if os.name == "nt" else "reactor")
        sp.run([cc, "-std=c11", "-DMEO_RUNTIME_VALIDATE", directory / "reactor.c",
                "-o", exe], check=True)
        check(exe)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True)
    parser.add_argument("--cc", required=True)
    args = parser.parse_args()
    run(args.compiler, args.cc)
