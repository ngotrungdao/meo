"""Static TCP stream map CLI, rejection, native lifetime and allocation checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import sys
import tempfile

from tests.concurrency.tasks.scheduler import FIX, run, toolchain


def project(root, compiler, live):
    run(root, compiler, "create", "cli", "streams")
    app = root / "streams"
    src = app / "src/streams/main.meo"
    body = "module streams;\n" + (FIX / "concurrency/tasks/scheduler/streams.meo").read_text(encoding="utf8")
    src.write_text(body, encoding="utf8")
    run(app, compiler, "check")
    run(app, compiler, "build")
    exe = app / "build" / ("streams" + compiler.suffix)
    if run(app, compiler, "run").stdout.strip() != "offline":
        raise RuntimeError("missing connection did not short-circuit")
    old = exe.read_bytes()
    print("PASS static map initialization and absent key skips arguments", flush=True)
    site = "Server.s_peers.insert(1, s_listener.acceptAsync(3000));"
    for replacement, reason in [
        ("Server.s_peers.insert(1, s_client);", "direct listener.acceptAsync"),
        ('Server.s_peers.insert(1, net.connectAsync("127.0.0.1", 0));', "direct listener.acceptAsync"),
        ("Server.s_peers.replace(1, s_listener.acceptAsync(10));", "require removal"),
        ("Server.s_peers[1].readAsync(s_data, 0, 1, 10);", "map[key]?."),
        ("Server.s_peers[1]?.close();", "only readAsync and writeAsync"),
        ("bool v_bad = Server.s_peers[1] == null;", "do not expose"),
        ("Task<void> s_bad = async { " + site + " };", "cannot capture strong owner"),
        ("atomic { " + site + " }", "atomic"),
        ("atomic { Server.s_peers[1]?.readAsync(s_data, 0, 1, 1); }", "atomic"),
        ("Map<int64, embed net.TcpStream> s_local = new Map<int64, embed net.TcpStream>();", "TcpStream"),
    ]:
        src.write_text(body.replace(site, replacement), encoding="utf8")
        p = run(app, compiler, "check", status=1)
        if reason not in p.stderr or "main.meo" not in p.stderr:
            raise RuntimeError((replacement, p))
    run(app, compiler, "build", status=1)
    if exe.read_bytes() != old:
        raise RuntimeError("rejection replaced previous executable")
    print("PASS direct creation, scope, access, suspension diagnostics and rollback", flush=True)
    src.write_text(body, encoding="utf8")
    if live:
        if run(app, compiler, "run", "--", "live").stdout.strip() != "live":
            raise RuntimeError("live CLI output")
        run(app, compiler, "build", "--debug")
        if run(app, exe.parent / "debug" / exe.name, "live").stdout.strip() != "live":
            raise RuntimeError("debug output")
        print("PASS loopback echo, timeout, busy, removal, expiry and shutdown", flush=True)
    run(app, compiler, "--emit-c", src, "program.c")
    probe = app / ("tracked" + compiler.suffix)
    flags = ["-lws2_32"] if sys.platform == "win32" else []
    run(app, *toolchain(compiler), "-I", app, "-I", FIX, "-I", compiler.parent / "stdlib",
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DISOLATE_PROBE",
        "-DPROCESS_ARGUMENT_PROBE", "-DMEO_TCP_PROBE", "-DMEO_AUTHOR_PROBE",
        FIX / "concurrency/tasks/scheduler/stream_ledger.c", "-lm", *flags, "-o", probe)

    def check(mode, sockets, deny=0):
        p = run(app, probe, mode, status=int(bool(deny)), timeout=20,
                env=dict(os.environ, MEO_STREAM_DENY=str(deny)))
        if (not re.search(r"peak \d+ final 0", p.stderr) or
                f"sockets {sockets}/{sockets} live 0" not in p.stderr or
                (deny and ("MEO map allocation failed" not in p.stderr or "denied commit" not in p.stderr)) or
                (not deny and p.stdout.strip() != mode)):
            raise RuntimeError((mode, deny, p))
        print("PASS", mode, "denial", deny, p.stderr.strip(), flush=True)
    check("offline", 0)
    if live:
        check("live", 15)
        check("live", 3, 1)
        check("live", 3, 2)
        check("live", 15)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--loopback", action="store_true")
    args = parser.parse_args()
    if args.loopback and sys.platform not in ("linux", "darwin"):
        parser.error("loopback only on approved Linux and macOS hosts")
    with tempfile.TemporaryDirectory(prefix="meo-stream-map-") as folder:
        project(Path(folder), args.compiler.resolve(), args.loopback)
