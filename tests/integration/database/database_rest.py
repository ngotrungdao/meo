"""REST example, project workflow and explicitly opted-in local transfers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import shutil
import ssl
import subprocess
import sys
import tempfile
import time
from threading import Barrier
from types import SimpleNamespace

from tests.stdlib.network.loopback_tests import Handler, certificate, command, compile_probe, require, server

ROOT = TESTS.parent
EXAMPLE = ROOT / "examples/rest_client/src/rest_client"
TOKEN = "test-Only_26.2+/=="
TEXT = '"héllo"\n\\🙂' + "a" * 5000
DATA = bytes(range(256)) * 80 + b"\0end"
OUTPUT = "reply data.bin"
CA = ("--ca", "local.pem")
AUTH = (*CA, "--token-file", "token.txt")


class RestHandler(Handler):
    def do_POST(self):
        size = int(self.headers.get("Content-Length", "0"))
        if self.path == "/interrupted":
            self.close_connection = True
            self.server.prefixes.append((size, self.rfile.read(1)))
            return
        if (self.path != "/messages" or not self.server.tls or
                self.headers.get_all("Authorization") != ["Bearer " + TOKEN] or
                self.headers.get_all("Content-Type") != ["application/json"] or
                not 4096 < size <= 65536 or json.loads(self.rfile.read(size)) != {"message": TEXT}):
            self.send_error(400)
            return
        self.server.uploads.append(size)
        self.wfile.write(b'HTTP/1.1 201 Created\r\nContent-Length: 8\r\n\r\n{"id":7}')

    def do_GET(self):
        if self.path in ("/pair/a", "/pair/b"):
            # A serialized client cannot get past this two-request rendezvous.
            self.server.pair.wait(timeout=3)
            body = b"a" if self.path.endswith("/a") else b"bb"
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n" %
                             len(body) + body)
            self.close_connection = True
            return
        if self.path == "/data":
            if not self.server.tls or self.headers.get_all("Authorization") != ["Bearer " + TOKEN]:
                self.wfile.write(b"HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n")
                return
            self.wfile.write(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n")
            for part in (DATA[:1], DATA[1:5000], DATA[5000:]):
                self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
            self.wfile.write(b"0\r\nX-Test: done\r\n\r\n")
        elif self.path == "/large":
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 1048577\r\n\r\n")
        elif self.path == "/pause":
            self.close_connection = True
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 7\r\n\r\npart")
            time.sleep(.75)
        else:
            if self.path in ("/must-not-replay", "/"):
                self.server.unexpected.append(self.path)
            super().do_GET()


def probe(compiler, app):
    src = app / "src/rest_client"
    command(app, compiler, "--emit-c", src / "client.meo", src / "main.meo", app / "program.c")
    flags = []
    if os.name == "nt":
        flags = ["-lws2_32"]
    elif sys.platform == "darwin":
        flags = ["-framework", "Network", "-framework", "Security", "-framework", "CoreFoundation"]
    exe, env = compile_probe(SimpleNamespace(root=app, compiler=compiler), "tracked",
                             ROOT / "tests/memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib",
                             os.name != "nt", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                             "-DMEO_COUNT_ATTEMPTS", "-DISOLATE_PROBE", "-DPROCESS_ARGUMENT_PROBE",
                             "-DMEO_AUTHOR_PROBE", "-DMEO_TLS_AUDIT", "-DMEO_REST_RESIZE_PROBE", *flags)
    env.pop("MEO_DENY", None)
    env.pop("MEO_REPEAT", None)
    env.pop("MEO_DENY_DOWNLOAD", None)
    return exe, env


def run(app, exe, args, status=0, error=b"", env=None):
    p = subprocess.run([exe, *args], cwd=app, capture_output=True, timeout=30, env=env)
    require(TOKEN.encode() not in p.stderr + p.stdout, "credential in diagnostics")
    require(p.returncode == status and error in p.stderr and (not status or not p.stdout), p)
    if env is not None:
        peak = re.search(rb"peak (\d+) final 0\s*$", p.stderr, re.M)
        owners = re.search(rb"TLS owners (\d+) peak \d+ released \1 active 0", p.stderr)
        pairs = re.search(rb"TLS connections (\d+)/(\d+) operations (\d+)/(\d+) borrowed bytes (\d+)/(\d+)", p.stderr)
        require(peak and owners and pairs and pairs.groups()[::2] == pairs.groups()[1::2] and
                b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr, p)
        if status == 0 or "MEO_DENY_DOWNLOAD" in env:
            require(int(owners[1]) > 0 and (os.name == "nt" or all(map(int, pairs.groups()))), p)
            print("PASS tracked", "pair" if "pair" in args else "post" if "post" in args else "get" if "get" in args else "recovery",
                  "status", status, "peak", peak[1].decode(), "final 0",
                  owners[0].decode(), pairs[0].decode(), flush=True)
    return p.stdout.strip()


def project(compiler, root):
    command(root, compiler, "create", "cli", "rest_client")
    app = root / "rest_client"
    for name in ("client.meo", "main.meo"):
        shutil.copyfile(EXAMPLE / name, app / "src/rest_client" / name)
    (app / "message.txt").write_bytes(TEXT.encode())
    (app / "token.txt").write_bytes((TOKEN + "\r\n").encode())
    (app / "bad.txt").write_bytes((TOKEN + "\r\nX-Test: value").encode())
    (app / "padding.txt").write_bytes(b"bad=padding")
    (app / "big.txt").write_bytes(b"a" * 8193)
    command(app, compiler, "check")
    command(app, compiler, "build")
    exe = app / "build" / ("rest_client" + compiler.suffix)
    require(b"--token-file" in command(app, compiler, "run", "--", "--help"), "project help")
    target = "http://127.0.0.1/"
    get = ("get", target, OUTPUT)
    (app / OUTPUT).write_bytes(b"old")
    for args, error in [
        (("--timeout-ms", "0", *get), b"invalid timeout"),
        (("--token-file", "bad.txt", *get), b"invalid bearer"),
        (("--token-file", "padding.txt", *get), b"invalid bearer"),
        (("--token-file", "token.txt", *get), b"HTTPS required"),
        ((*CA, *get), b"HTTPS required"),
        (("post", target, "big.txt", OUTPUT), b"big.txt"),
        (("get", target), b"usage"),
    ]:
        run(app, exe, args, 2, error)
        require((app / OUTPUT).read_bytes() == b"old", args)
    print("PASS project create, check, build, run, CLI rejection and unchanged output", flush=True)
    return app, exe


def transfers(compiler, app, exe, rounds=1):
    certificate(app)
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(app / "local.pem", app / "key.pem")
    command(app, compiler, "build", "--debug")
    tracked, env = probe(compiler, app)
    output = app / OUTPUT
    with server(handler=RestHandler) as plain, server(tls, handler=RestHandler) as secure:
        plain.unexpected = []
        secure.unexpected = []
        base = f"http://127.0.0.1:{plain.server_port}"
        host = f"https://localhost:{secure.server_port}"
        wrong = f"https://127.0.0.1:{secure.server_port}"
        for endpoint, srv, options in ((base, plain, ()), (host, secure, CA)):
            srv.pair = Barrier(2)
            pair = (*options, "--timeout-ms", "5000", "pair", endpoint + "/pair/a", endpoint + "/pair/b", "batch")
            for program, settings in ((exe, None), (tracked, env)) * rounds:
                require(run(app, program, pair, env=settings).splitlines() ==
                        [b"HTTP 200 1 bytes", b"HTTP 200 2 bytes"], "overlapping pair")
                for suffix, expected in ((".1", b"a"), (".2", b"bb")):
                    path = app / ("batch" + suffix)
                    require(path.read_bytes() == expected, "pair order")
                    path.unlink()
        print(f"PASS {rounds} rounds of simultaneous HTTP and HTTPS pairs with ordered reports", flush=True)
        post = (*AUTH, "post", host + "/messages", "message.txt", OUTPUT)
        get = (*AUTH, "get", host + "/data", OUTPUT)
        require(command(app, compiler, "run", "--", *post) == b"HTTP 201 8 bytes" and
                output.read_bytes() == b'{"id":7}', "project POST")
        for binary, settings in [(exe, None), (exe.parent / "debug" / exe.name, None), (tracked, env)]:
            require(run(app, binary, post, env=settings) == b"HTTP 201 8 bytes" and
                    output.read_bytes() == b'{"id":7}', "JSON POST")
            require(run(app, binary, get, env=settings) == f"HTTP 200 {len(DATA)} bytes".encode() and
                    output.read_bytes() == DATA, "chunked GET")
            for args, error in [
                ((*CA, "get", host + "/data", OUTPUT), b"HTTP 401"),
                ((*AUTH, "get", host + "/redirect", OUTPUT), b"HTTP 302"),
                ((*AUTH, "get", wrong + "/data", OUTPUT), b"HTTP error transfer"),
                (("get", host + "/data", OUTPUT), b"HTTP error transfer"),
                (("get", base + "/short", OUTPUT), b"HTTP error incomplete"),
                (("get", base + "/large", OUTPUT), b"HTTP error transfer"),
                ((*get[:-1], "src"), b"file error"),
            ]:
                run(app, binary, args, 2, error, settings)
                require(output.read_bytes() == DATA, args)
            run(app, binary, ("--timeout-ms", "250", "get", base + "/pause", OUTPUT),
                124, b"timed out", settings)
            require(output.read_bytes() == DATA, "timeout published partial bytes")
        require(len(secure.uploads) == 4, secure.uploads)
        print("PASS HTTPS, JSON, authentication, trust, binary chunks, limits, deadline and publication", flush=True)
        for point in (1, 3, 7, 12, 20, 42):
            for repeat in ({}, {"MEO_REPEAT": "repeat"}):
                run(app, tracked, post, 1, env={**env, **repeat, "MEO_DENY": str(point)})
                require(output.read_bytes() == DATA, point)
        output.write_bytes(b"previous")
        run(app, tracked, get, 1, b"deny download resize", {**env, "MEO_DENY_DOWNLOAD": "1"})
        require(output.read_bytes() == b"previous", "resize failure replaced output")
        require(run(app, tracked, post, env=env) == b"HTTP 201 8 bytes" and
                len(secure.uploads) == 5, secure.uploads)
        print("PASS 12 early allocation failures, download resize denial and successful retry", flush=True)

        shutil.copyfile(ROOT / "tests/integration/database/database/rest_recovery.meo", app / "src/rest_client/main.meo")
        command(app, compiler, "build")
        require(command(app, compiler, "run", "--", base) == b"recovery-ok", "project recovery")
        tracked, env = probe(compiler, app)
        require(run(app, tracked, (base,), env=env) == b"recovery-ok", "tracked recovery")
        require(plain.prefixes == [(secure.uploads[0], b"{")] * 2, plain.prefixes)
        require(not plain.unexpected and not secure.unexpected, (plain.unexpected, secure.unexpected))
        print("PASS reuse, stale close, interrupted upload, no replay, deadline and fresh requests", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--loopback", action="store_true", help="also run authorized local HTTP and HTTPS tests")
    parser.add_argument("--rounds", type=int, choices=range(1, 5), default=1,
                        help="repeat each local request pair with explicit contention approval")
    args = parser.parse_args()
    if args.rounds > 1 and not args.loopback:
        parser.error("repeated local transfers require --loopback")
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo-rest-") as root:
        app, exe = project(compiler, Path(root))
        if args.loopback:
            transfers(compiler, app, exe, args.rounds)
        else:
            print("SKIP loopback (requires explicit approval and --loopback)")


if __name__ == "__main__":
    main()
