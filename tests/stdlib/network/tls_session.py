"""Run the TLS session against gated native work, optionally also Linux loopback."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from concurrent.futures import ThreadPoolExecutor
import re
import socket
import ssl
import sys
import os
import tempfile
from unittest.mock import patch

from types import SimpleNamespace
from tests.stdlib.utilities.codec_tests import compile_probe
from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.interop.resources.permanent_fields import HERE, ROOT

MOCK = """
uint8_t *meoTlsCreate(const char *host, int64_t port, _Bool secure, const char *ca) {
    return field_open(field_opens() ? 42 : 99);
}
void meoTlsFree(uint8_t *p) { field_drop(p); }
static int64_t actions[16];
int64_t meoTlsPrepare(void *p, int64_t action, int64_t count) {
    actions[(uint8_t *)p - field_tokens] = action;
    return 0;
}
int64_t meoTlsWork(uint8_t *data, int64_t n, const uint8_t *p, void *context) {
    if (!actions[p - field_tokens]) return 0;
    return field_work(data, n, p, context);
}
"""

CASE = """
void main() {
    own Session session = new Session();
    weak Session sessionView = &session;
    session.connectAsync("localhost", PORT, true, "local.pem", 5000);
    {
        own Task<void> job = async {
            own io.Buffer pending = new io.Buffer(8);
            weak io.Buffer pendingView = &pending;
            sessionView?.readAsync(pendingView, 1, 5000);
            print("unexpected delivery");
        };
        WAIT
        try {
            session.connectAsync("localhost", PORT, true, "local.pem", 5000);
            print("overlap accepted");
        } catch (TransportError busyValue) { print(busyValue.stage); }
    }
    yield(5);
    session.connectAsync("localhost", PORT, true, "local.pem", 5000);
    RESUME
    io.Buffer reply = new io.Buffer(8);
    weak io.Buffer replyView = &reply;
    print(session.readAsync(replyView, 1, 5000));
    print(reply.count());
    session.close();
    session.close();
    VERIFY
}
"""


def exercise(app, compiler, source, *, network=False):
    (app / "src/probe/main.meo").write_text(source, encoding="utf-8")
    invoke(app, compiler, "check")
    invoke(app, compiler, "build")
    invoke(app, compiler, "build", "--debug")
    args = [] if network else ["--c-header", app / "provider.h"]
    invoke(app, compiler, "--emit-c", *args, "src/probe/main.meo", "program.c")
    flags = ["-DMEO_TLS_AUDIT"] if network else []
    probe = ROOT / "tests/memory/allocations/providers/allocation_probe.c"
    if not network:
        probe = app / "audit.c"
        # Compile the existing retirement audit beside this project's mock provider.
        probe.write_text((HERE / "account.c").read_text(encoding="utf-8"), encoding="utf-8")
    tracked, env = compile_probe(SimpleNamespace(root=app, compiler=compiler), "tracked",
        probe, compiler.parent / "stdlib",
        sys.platform == "linux", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
        "-DISOLATE_PROBE", *flags)
    for budget in ("10000", "0"):
        with patch.dict(os.environ, env, MEO_CLEANUP_BUDGET=budget):
            result = invoke(app, compiler, "run")
            debug = invoke(app, app / "build/debug" / ("probe" + compiler.suffix))
            audit = invoke(app, tracked)
            retirement = "released 2 active 0" if network else "owners 2 releases 2 pending 0"
            if not re.search(r"^peak \d+ final 0$", audit.stderr, re.M) or retirement not in audit.stderr:
                raise RuntimeError(audit)
            print(audit.stderr.strip())
        warning = "MEO task cancellation cleanup budget exhausted"
        for run in (result, debug, audit):
            if (run.stdout.strip() != "connect\n1\n1" or "unobserved" in run.stderr or
                    run.stderr.count(warning) != int(budget == "0")):
                raise RuntimeError((budget, run))
        print("passed cleanup budget", budget)
    if not network:
        published = PublishedProject(app, compiler, app / "build" / ("probe" + compiler.suffix))
        bad = source.replace("readAsync(replyView,", "readAsync(reply,", 1)
        (app / "src/probe/main.meo").write_text(bad, encoding="utf-8")
        published.reject("TLS owner argument", "strong argument", bad[:bad.index("readAsync(reply,")].count("\n") + 1)
        published.verify("connect\n1\n1")


def offline(app, compiler):
    provider = (HERE / "provider.c").read_text()
    (app / "provider.c").write_text(provider + MOCK)
    (app / "provider.h").write_text((HERE / "provider.h").read_text() + """
uint8_t *meoTlsCreate(const char *, int64_t, _Bool, const char *);
void meoTlsFree(uint8_t *);
int64_t meoTlsPrepare(void *, int64_t, int64_t);
int64_t meoTlsWork(uint8_t *, int64_t, const uint8_t *, void *);
""")
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource = "provider.c"\n')
    api = (ROOT / "stdlib/tls/src/tls/api.meo").read_text()
    fields = (HERE / "fields.meo").read_text().split("class Box")[0]
    lifetime = (HERE / "lifetime.meo").read_text()
    wait = lifetime[lifetime.index("void waitReleased"):].split("\n}")[0] + "\n}\n"
    source = api.replace("module tls;", "module probe;\n" + fields.split("\n")[0])
    source += fields.split("\n", 1)[1] + wait
    exercise(app, compiler, source + CASE.replace("PORT", "443").replace(
        "WAIT", "waitStarted(1);").replace("RESUME", """
        unsafe { verify(field_drops() == 0, 11); field_resume(); }
        waitReleased(1);
    """).replace("VERIFY", "waitReleased(2); unsafe { verify(field_opens() == 2, 12); }"))


def live(app, compiler):
    from tests.stdlib.network.loopback_tests import certificate

    certificate(app)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(app / "local.pem", app / "key.pem")

    def serve():
        for _ in range(6):
            for reply in (False, True):
                conn, _ = listener.accept()
                with conn:
                    conn.settimeout(8)
                    with context.wrap_socket(conn, server_side=True) as peer:
                        if reply:
                            peer.sendall(b"*")
                        elif peer.recv(1):
                            raise RuntimeError("unexpected client data")

    with socket.socket() as listener, ThreadPoolExecutor(1) as pool:
        listener.bind(("127.0.0.1", 0))
        listener.listen(2)
        listener.settimeout(60)
        server = pool.submit(serve)
        try:
            source = "module probe;\nimport std.io;\nimport std.tls;\nimport std.console { print };\n"
            exercise(app, compiler, source + CASE.replace("Session", "tls.Session").replace("TransportError", "tls.TransportError").replace(
                "PORT", str(listener.getsockname()[1])).replace("WAIT", "yield(50);").replace(
                "RESUME", "").replace("VERIFY", ""), network=True)
            server.result()
        finally:
            listener.shutdown(socket.SHUT_RDWR)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--wsl-loopback", action="store_true")
    args = parser.parse_args()
    c = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        invoke(directory, c, "create", "cli", "probe")
        if args.wsl_loopback and sys.platform != "linux":
            parser.error("WSL Linux only")
        (live if args.wsl_loopback else offline)(Path(directory) / "probe", c)
