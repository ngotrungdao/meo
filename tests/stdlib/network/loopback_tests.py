"""Opt-in Phase 24 bounded loopback and allocation checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import base64
import hashlib
from contextlib import ExitStack, contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
import re
import shutil
import ssl
import subprocess
import sys
import tempfile
from threading import Thread
import time
from types import SimpleNamespace

from tests.stdlib.utilities.codec_tests import HERE, command, compile_probe, require

FIX = HERE / "stdlib/network/loopback"


def http_files(package):
    result = {}
    for path in package.rglob("*"):
        require(not path.is_symlink(), path)
        if path.is_dir():
            continue
        name = path.relative_to(package).as_posix()
        data = path.read_text(encoding="utf8")
        if name == "meo.toml":
            require(re.fullmatch(r'\s*\[package\]\s*name\s*=\s*"http"\s*kind\s*=\s*"library"'
                                 r'\s*stdlib_revision\s*=\s*\d+\s*', data), path)
        else:
            require(name.startswith("src/http/") and path.suffix == ".meo", path)
            require(not re.search(r'\bextern\b|\bunsafe\b|meo(?:Http|Ws)\w*|libcurl|curl_', data, re.I), path)
        result[name] = data
    require({"meo.toml", "src/http/api.meo"} <= result.keys(), package)
    return result


def boundary(compiler, root):
    repo = TESTS.parent
    package = repo / "stdlib/http"
    require(http_files(package) == http_files(compiler.parent / "stdlib/http"), "installed HTTP drift")
    for directory in (repo / "compiler/src", repo / "runtime"):
        for path in directory.rglob("*"):
            if path.suffix in (".c", ".h", ".inc") and path != repo / "compiler/src/embedded_basic.h":
                require(not re.search(rb"meoHttp|meoWs[A-Z]|libcurl|curl_easy|std\.http\b|"
                                      rb"Sec-WebSocket-|HTTP/1\.1|258EAFA5-E914", path.read_bytes()), path)
    for i, (name, content) in enumerate((("native/http.h", ""), ("meo.toml", "[native]"),
                                         ("src/http/api.meo", 'extern "C" void call();'),
                                         ("src/http/api.meo", "meoHttpOpen();"))):
        sample = shutil.copytree(package, root / f"invalid{i}")
        path = sample / name
        path.parent.mkdir(exist_ok=True)
        with path.open("a") as out:
            out.write("\n" + content)
        try:
            http_files(sample)
        except RuntimeError as exc:
            require(str(path) in str(exc), exc)
        else:
            raise AssertionError(name)
    print("PASS source and installed HTTP boundary, compiler/runtime scan and four negative controls", flush=True)


def loaded(app, exe, args, expected):
    if sys.platform == "darwin":
        trace = {"DYLD_PRINT_LIBRARIES": "1"}
        marker = b"libsystem"
    elif sys.platform.startswith("linux"):
        trace = {"LD_DEBUG": "libs"}
        marker = b"calling init:"
    else:
        return
    proc = subprocess.run([exe, *args], cwd=app, env={**os.environ, **trace},
                          timeout=25, capture_output=True)
    require(proc.returncode == 0 and proc.stdout.strip() == expected, proc)
    log = proc.stderr.lower()
    require(marker in log, (exe, log[-1000:]))
    curl = [line for line in log.splitlines() if b"libcurl" in line]
    if sys.platform == "darwin" and curl and exe.name != "unrelated":
        # Compare the exact image UUID and path with Apple's framework alone.
        # Never classify a bundled or application-selected library as system.
        control = app / "network-control"
        source = app / "network-control.c"
        source.write_text('#include <Network/Network.h>\nint main(void) {'
                          'nw_endpoint_t ep = nw_endpoint_create_host("localhost", "443");'
                          'nw_release(ep); return 0; }\n')
        command(app, "/usr/bin/clang", source, "-framework", "Network", "-o", control)
        dependencies(app, control)
        ref = subprocess.run([control], cwd=app, env={**os.environ, **trace},
                             capture_output=True, timeout=10, check=True)
        images = [line.split(b"]: ", 1)[-1] for line in ref.stderr.lower().splitlines()]
        require(b"/network.framework/" in log and len(curl) == 1, curl)
        image = curl[0].split(b"]: ", 1)[-1]
        require(re.fullmatch(rb"<[0-9a-f-]+> /usr/lib/libcurl\.4\.dylib", image)
                and image in images, (exe, curl))
        print("OBSERVED", exe.name, "same Apple system curl image as Network.framework control",
              image.decode(), flush=True)
    else:
        require(not curl, (exe, curl))
        print("PASS", exe.name, "runtime loader trace without libcurl", flush=True)
    if os.environ.get("MEO_HTTP_MINIMAL_LINUX") == "1" and exe.name != "services":
        # Only the executable, temporary CA, resolver files and named system
        # libraries are visible. Keep the loopback fixture on the same host.
        cmd = ["bwrap", "--die-with-parent", "--dev", "/dev", "--clearenv",
               "--ro-bind", exe, "/app/test", "--chdir", "/app"]
        files = ["/etc/hosts", "/etc/nsswitch.conf", "/lib64/ld-linux-x86-64.so.2"]
        for lib in ("libc.so.6", "libm.so.6", "libgcc_s.so.1", "libz.so.1", "libzstd.so.1",
                    "libssl.so.3", "libcrypto.so.3"):
            files.append("/lib/x86_64-linux-gnu/" + lib)
        for path in files:
            cmd.extend(["--ro-bind", path, path])
        if (app / "local.pem").exists():
            cmd.extend(["--ro-bind", app / "local.pem", "/app/local.pem"])
        run = subprocess.run([*cmd, "/app/test", *args], cwd=app, timeout=15, capture_output=True)
        require(run.returncode == 0 and run.stdout.strip() == expected, run)
        print("PASS", exe.name, "minimal Linux filesystem without libcurl", flush=True)


def certificate(app):
    if os.name == "nt":
        command(app, "pwsh", "-NoProfile", "-NonInteractive", "-Command", """
$ErrorActionPreference='Stop'
$key=[Security.Cryptography.RSA]::Create(2048)
try {
    $req=[Security.Cryptography.X509Certificates.CertificateRequest]::new('CN=localhost',$key,
        [Security.Cryptography.HashAlgorithmName]::SHA256,[Security.Cryptography.RSASignaturePadding]::Pkcs1)
    $san=[Security.Cryptography.X509Certificates.SubjectAlternativeNameBuilder]::new()
    $san.AddDnsName('localhost')
    $req.CertificateExtensions.Add($san.Build())
    $req.CertificateExtensions.Add([Security.Cryptography.X509Certificates.X509BasicConstraintsExtension]::new($true,$false,0,$true))
    $cert=$req.CreateSelfSigned([DateTimeOffset]::UtcNow.AddMinutes(-5),[DateTimeOffset]::UtcNow.AddDays(1))
    try {
        [IO.File]::WriteAllText('local.pem',$cert.ExportCertificatePem())
        [IO.File]::WriteAllText('key.pem',$key.ExportPkcs8PrivateKeyPem())
    } finally { $cert.Dispose() }
    $old=$req.CreateSelfSigned([DateTimeOffset]::UtcNow.AddDays(-3),[DateTimeOffset]::UtcNow.AddDays(-1))
    try { [IO.File]::WriteAllText('expired.pem',$old.ExportCertificatePem()) }
    finally { $old.Dispose() }
} finally { $key.Dispose() }
""")
    else:
        (app / "test.cnf").write_text("""[req]
distinguished_name=dn
prompt=no
x509_extensions=ext
[dn]
CN=localhost
[ext]
subjectAltName=DNS:localhost
extendedKeyUsage=serverAuth
basicConstraints=critical,CA:TRUE
[ca]
default_ca=authority
[authority]
database=index
serial=serial
new_certs_dir=.
default_md=sha256
certificate=local.pem
private_key=key.pem
policy=policy
[policy]
commonName=supplied
[leaf]
subjectAltName=DNS:localhost
extendedKeyUsage=serverAuth
basicConstraints=critical,CA:FALSE
""")
        command(app, "openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes",
                "-config", "test.cnf", "-days", "1", "-keyout", "key.pem", "-out", "local.pem")
        (app / "index").touch()
        (app / "serial").write_text("01\n")
        command(app, "openssl", "req", "-new", "-config", "test.cnf", "-subj", "/CN=expired-test", "-nodes",
                "-newkey", "rsa:2048", "-keyout", "old.key", "-out", "req.pem")
        command(app, "openssl", "ca", "-batch", "-config", "test.cnf", "-extensions", "leaf",
                "-startdate", "200101000000Z", "-enddate", "200102000000Z", "-notext",
                "-in", "req.pem", "-out", "expired.pem")


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/silent-close":
            self.close_connection = True
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok")
            return
        if self.path == "/wire?a=%20":
            if (self.raw_requestline != b"GET /wire?a=%20 HTTP/1.1\r\n" or
                    self.headers.get_all("X-Check") != ["ok"] or "Another" in self.headers or
                    self.headers.get("Host") != f"127.0.0.1:{self.server.server_port}"):
                self.send_error(400)
                return
            for part in (b"HTTP/1.1 200 OK\r", b"\nContent-Length: 2\r\n\r", b"\nA", b"B"):
                self.wfile.write(part)
                time.sleep(.002)
            return
        if self.path == "/ambiguous":
            self.used = True
            self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 2\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n")
            return
        if self.path == "/wrong-accept":
            self.wfile.write(b"HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\n"
                             b"Upgrade: websocket\r\nSec-WebSocket-Accept: wrong\r\n\r\n\x81\x02ok")
            self.close_connection = True
            return
        if self.path == "/socket":
            key = self.headers["Sec-WebSocket-Key"]
            digest = hashlib.sha1((key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11").encode()).digest()
            self.wfile.write(b"HTTP/1.1 101 Switching Protocols\r\nConnection: Upgrade\r\n"
                             b"Upgrade: websocket\r\nSec-WebSocket-Accept: " + base64.b64encode(digest) +
                             b"\r\n\r\n\x81\x02ok\x88\x00")
            self.close_connection = True
            close = self.rfile.read(6)
            self.server.closes.append(len(close) == 6 and close[:2] == b"\x88\x80")
            return
        if self.path == "/chunks":
            self.used = True
            self.wfile.write(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                             b"1\r\no\r\n1\r\nk\r\n0\r\nX-Test: done\r\n\r\n")
            return
        if self.path in ("/eof", "/short"):
            self.close_connection = True
            length = b"Content-Length: 4\r\n" if self.path == "/short" else b""
            self.wfile.write(b"HTTP/1.1 200 OK\r\nConnection: close\r\n" + length + b"\r\nok")
            return
        if self.path == "/slow":
            time.sleep(.12)
        if self.path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        self.reply(b"ok")

    def do_POST(self):
        if self.path == "/interrupted":
            self.close_connection = True
            if self.rfile.read(1) == b"A":
                self.server.prefixes.append(b"A")
            return
        if self.path != "/echo" or self.headers.get("X-Phase") != "24" or self.headers.get("Content-Length") != "20000":
            self.send_error(400)
            return
        started = time.monotonic_ns()
        body = self.rfile.read(20000)
        self.server.uploads.append(len(body) * 1e9 / max(1, time.monotonic_ns() - started))
        self.reply(body)

    def reply(self, data):
        self.send_response(200)
        if getattr(self, "used", False):
            self.send_header("X-Reused", "yes")
        self.used = True
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)


class Server(ThreadingHTTPServer):
    stalled = False
    daemon_threads = False
    tls = None

    def get_request(self):
        sock, addr = super().get_request()
        sock.settimeout(4)
        try:
            if self.tls:
                sock = self.tls.wrap_socket(sock, server_side=True)
            return sock, addr
        except BaseException:
            sock.close()
            raise

    def finish_request(self, request, addr):
        if self.stalled:
            try:
                request.recv(4096)
                time.sleep(.4)
            except ConnectionError:
                pass
            return
        try:
            super().finish_request(request, addr)
        except ConnectionError:
            pass  # expected on cancellation


@contextmanager
def server(tls=None, stalled=False, handler=Handler):
    with Server(("127.0.0.1", 0), handler) as srv:
        srv.uploads = []
        srv.prefixes = []
        srv.closes = []
        srv.tls = tls
        srv.stalled = stalled
        thread = Thread(target=srv.serve_forever, args=(.05,))
        thread.start()
        try:
            yield srv
        finally:
            srv.shutdown()
            thread.join(5)
            require(not thread.is_alive(), "server failed to stop")


def audit(compiler, app, source, sanitize, expected, args=(), flags=(), headers=(), deny=()):
    command(app, compiler, "--emit-c", *(arg for h in headers for arg in ("--c-header", h)),
            source, app / "program.c")
    if args:
        flags = [*flags, "-DMEO_TLS_AUDIT"]
    if args and sys.platform == "darwin":
        flags = [*flags, "-framework", "Network", "-framework", "Security", "-framework", "CoreFoundation"]
    if os.name == "nt" and source.name in ("network.meo", "protocol.meo", "masking.meo", "checks.meo", "cost.meo", "unavailable.meo"):
        flags = [*flags, "-lws2_32"]
    exe, env = compile_probe(SimpleNamespace(root=app, compiler=compiler), "audit",
                             HERE / "memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", sanitize,
                             "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
                             "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE", "-DMEO_AUTHOR_PROBE", *flags)
    if source.name == "faults.meo":
        for site in range(1, 5):
            p = subprocess.run([exe, *args], capture_output=True, cwd=app, timeout=10,
                               env={**env, "MEO_HTTP_FAULT": str(site)})
            require(p.returncode == 1 and f"deny at site {site}".encode() in p.stderr
                    and b"final 0" in p.stderr and b"active 0" in p.stderr
                    and b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr
                    and b"Failed'" not in p.stderr, p)
            if site == 4:
                require(b"TLS owners 1 peak 1 released 1 active 0" in p.stderr, p)
        print("PASS forced handshake, frame, request and active download allocation failures", flush=True)
    if args and source.name == "network.meo":
        for fail in (3, 8, 12, 16, 20):
            p = subprocess.run([exe, *args, "admit"], capture_output=True, cwd=app, timeout=8,
                               env={**env, "MEO_DENY": str(fail)})
            require(p.returncode in (0, 1) and b"active 0" in p.stderr and b"final 0" in p.stderr and b"Sanitizer" not in p.stderr
                    and b"runtime error:" not in p.stderr and b"Failed'" not in p.stderr, p)
    for point in (*deny, None):
        env.pop("MEO_DENY", None)
        if point:
            env["MEO_DENY"] = str(point)
        p = subprocess.run([exe, *args], capture_output=True, cwd=app, env=env, timeout=25)
        peak = re.search(rb"peak (\d+) final 0\s*$", p.stderr, re.M)
        require(peak and b"Sanitizer" not in p.stderr and b"runtime error:" not in p.stderr, p)
        require((p.returncode == 0 and p.stdout.strip() == expected) or
                (point and p.returncode == 1 and b"Failed'" not in p.stderr), p)
    if args:
        require(re.search(rb"TLS owners (\d+) peak \d+ released \1 active 0", p.stderr), p)
        pairs = re.search(rb"TLS connections (\d+)/(\d+) operations (\d+)/(\d+) borrowed bytes (\d+)/(\d+)", p.stderr)
        require(pairs and pairs.groups()[::2] == pairs.groups()[1::2], p)
        require(all(int(x) > 0 for x in pairs.groups()), pairs.groups())
        refs = re.search(rb"TLS provider references (\d+)/(\d+)", p.stderr)
        require(refs and refs[1] == refs[2], p)
        if source.name == "network.meo":
            require(int(refs[1]) > 0, p)
        print(p.stderr.decode(errors="replace")[-320:], flush=True)
    print("PASS", source.name, "peak", peak[1].decode(), "final 0", flush=True)
    if source.name in ("masking.meo", "cost.meo"):
        attempts = int(re.search(rb"allocation attempts (\d+)", p.stderr)[1])
        print("allocation attempts", attempts, flush=True)
        return attempts


def client_migration(compiler, root):
    command(root, compiler, "create", "cli", "migration")
    app = root / "migration"
    main = app / "src/migration/main.meo"
    exe = app / "build" / ("migration" + compiler.suffix)
    source = '''module migration;
import std.http;
import std.console { print };
void main() {
    http.Client s_client = new http.Client();
    s_client.stop();
    s_client.stop();
    print(s_client.host("https://[::1]:443/") + s_client.query("http://localhost/?ok"));
}
'''
    main.write_text(source)
    command(app, compiler, "build")
    require(command(app, compiler, "run") == b"[::1]ok", "client URL helpers")
    prior = exe.read_bytes()
    for arg in ('""', '"legacy.dll"'):
        main.write_text(source.replace("new http.Client()", f"new http.Client({arg})"))
        failed = subprocess.run([compiler, "build"], cwd=app, capture_output=True, timeout=60)
        errors = [line for line in failed.stderr.splitlines() if b"main.meo:" in line]
        require(failed.returncode != 0 and errors and b"main.meo:5" in errors[0]
                and b"too many arguments" in errors[0], failed.stderr)
        require(exe.read_bytes() == prior, "failed migration replaced the executable")
    main.write_text(source)
    require(command(app, compiler, "run") == b"[::1]ok", "migration retry")
    print("PASS Client(), old arity rejection and rollback", flush=True)


def offline(compiler, root, sanitize, baseline):
    if not baseline:
        boundary(compiler, root)
        client_migration(compiler, root)
    command(root, compiler, "create", "cli", "vectors")
    app = root / "vectors"
    (app / "oracle.bin").write_bytes(bytes(k ^ x for k in range(256) for x in range(256)))
    mask = (FIX / "masking.meo").read_text()
    protocol = (FIX / "protocol.meo").read_text()
    imports, body = mask.split("void masking()", 1)
    source = imports + protocol + "\nvoid masking()" + body
    matched = source + '\nvoid main() { protocol(); masking(); print("vectors-ok"); }\n'
    if not baseline:
        source = "import std.hash;\nimport std.encoding;\n" + source + "\n" + (FIX / "digest.meo").read_text()
    calls = "protocol(); masking();" + ("" if baseline else " digest();")
    source += '\nvoid main() { ' + calls + ' print("vectors-ok"); }\n'
    main = app / "src/vectors/main.meo"
    main.write_text("module vectors;\n" + source)
    command(app, compiler, "build")
    require(command(app, compiler, "run") == b"vectors-ok", "release")
    command(app, compiler, "build", "--debug")
    require(command(app, app / "build/debug" / ("vectors" + compiler.suffix)) == b"vectors-ok", "debug")
    raw = app / "masking.meo"
    # Exercise maximum size once under instrumentation. Repeat only in the timed build.
    raw.write_text(matched.replace("v_pass < 16", "v_pass < 1"))
    audit(compiler, app, raw, sanitize, b"vectors-ok", deny=(1, 5, 12))
    if not baseline:
        costs = []
        for length in (16, 2048):
            probe = app / "cost.meo"
            probe.write_text((FIX / "mask_cost.meo").read_text().replace("s_in, 16,", f"s_in, {length},"))
            costs.append(audit(compiler, app, probe, sanitize, b"ok"))
        require(costs[0] == costs[1], ("mask allocations grew with frame length", costs))
        extra = app / "checks.meo"
        extra.write_text(source.replace("v_pass < 16", "v_pass < 1"))
        audit(compiler, app, extra, sanitize, b"vectors-ok")
        audit(compiler, app, FIX / "unavailable.meo", sanitize, b"unavailable",
              flags=["-DMEO_TEST_LEGACY_DIGEST_FAILURE"])
    timed = matched.replace("int64 v_pass = 0;", "int64 v_start = time.monotonic(); int64 v_pass = 0;")
    timed = timed.replace("check(s_message[0] == 0", "print(time.elapsed(v_start)); check(s_message[0] == 0")
    main.write_text("module vectors;\n" + timed)
    command(app, compiler, "build")
    exe = app / "build" / ("vectors" + compiler.suffix)
    samples = [int(command(app, exe).removesuffix(b"vectors-ok")) for _ in range(3)]
    print("PASS 65536 mask pairs, debug/release, timed binary bytes", exe.stat().st_size,
          "16 x 65535 byte decode ms", samples, flush=True)


def dependencies(app, binary):
    if sys.platform == "darwin":
        libs = command(app, "otool", "-L", binary)
    elif sys.platform.startswith("linux"):
        libs = command(app, "readelf", "-d", binary)
    else:
        return
    require(b"libcurl" not in libs.lower(), libs)
    print("PASS", binary.name, "no direct libcurl dependency", flush=True)


def scripted(compiler, root, sanitize):
    command(root, compiler, "create", "cli", "scripted")
    app = root / "scripted"
    # Run the installed Session implementation against a private test ABI.
    api = (compiler.parent / "stdlib/tls/src/tls/api.meo").read_text()
    source = 'import std.console { print };\n' + api.split("module tls;", 1)[1] + (FIX / "fake.meo").read_text()
    header = app / "fake.h"
    header.write_bytes((FIX / "fake.h").read_bytes())
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="fake.h"\n')
    (app / "src/scripted/main.meo").write_text("module scripted;\n" + source)
    command(app, compiler, "build")
    dependencies(app, app / "build/scripted")
    require(command(app, compiler, "run") == b"drained", "fake transport did not drain")
    raw = app / "scripted.meo"
    raw.write_text(source)
    declarations = app / "adapter.h"
    declarations.write_text("#include <stdint.h>\n" + "".join(
        line.split("{", 1)[0] + ";\n" for line in header.read_text().splitlines()
        if line.startswith(("uint8_t *meo", "void meo", "int64_t "))))
    (app / "api.c").write_bytes(header.read_bytes())
    audit(compiler, app, raw, sanitize, b"drained", headers=[declarations],
          flags=["-DMEO_EXAMPLE_NATIVE_PROBE"], deny=(1, 3, 5, 8))


def standalone(compiler, root, cert, plain, secure):
    live = (FIX / "live.meo").read_text()
    common = (FIX / "protocol.meo").read_text().split("void protocol()", 1)[0]
    fetch = live[live.index("void fetch("):live.index("void clientFrames(")]
    frames = live[live.index("void clientFrames("):live.index("// Two slots")]
    for name, base, ca in (("plainweb", plain, ""), ("secureweb", secure, "local.pem"),
                           ("frames", secure, "local.pem")):
        command(root, compiler, "create", "cli", name)
        app = root / name
        source = f"module {name};\nimport std.tls;\nimport std.process;\n" + common
        if name == "frames":
            source += frames + 'void main() { clientFrames(process.argumentAt(0) ?? "", "local.pem");'
        else:
            source += fetch + 'void main() { http.Client s_client = new http.Client();'
            source += f' fetch(s_client, process.argumentAt(0) ?? "", "{ca}", 2, 2, 3000);'
        (app / f"src/{name}/main.meo").write_text(source + ' print("ok"); }\n')
        if ca:
            shutil.copyfile(cert, app / ca)
        command(app, compiler, "build")
        require(command(app, compiler, "run", "--", base) == b"ok", name)
        binary = app / "build" / name
        dependencies(app, binary)
        loaded(app, binary, [base], b"ok")


def test(compiler, root, sanitize):
    if os.name != "nt":
        command(root, compiler, "create", "cli", "unrelated")
        unrelated = root / "unrelated"
        command(unrelated, compiler, "build")
        dependencies(unrelated, unrelated / "build/unrelated")
        loaded(unrelated, unrelated / "build/unrelated", ["probe"], b"Hello, probe!")
        require(command(unrelated, compiler, "run", "--", "probe") == b"Hello, probe!", "unrelated CLI")
        scripted(compiler, root, sanitize)
    command(root, compiler, "create", "cli", "services")
    app = root / "services"
    live = (FIX / "live.meo").read_text().splitlines(True)
    protocol = (FIX / "protocol.meo").read_text()
    code = "".join(live[:4]) + protocol + "".join(live[4:])
    (app / "src/services/main.meo").write_text("module services;\n" + code)
    command(app, compiler, "build")
    dependencies(app, app / "build" / ("services" + compiler.suffix))
    certificate(app)
    tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tls.load_cert_chain(app / "local.pem", app / "key.pem")
    expired = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    expired.load_cert_chain(app / "expired.pem", app / ("key.pem" if os.name == "nt" else "old.key"))
    with ExitStack() as stack:
        plain = stack.enter_context(server())
        http = plain.server_port
        secure = stack.enter_context(server(tls))
        https = secure.server_port
        old = stack.enter_context(server(expired)).server_port
        stalled = stack.enter_context(server(stalled=True)).server_port
        args = (f"http://127.0.0.1:{http}", f"https://localhost:{https}", f"https://127.0.0.1:{https}",
                f"https://localhost:{old}", "expired.pem" if os.name == "nt" else "local.pem", str(stalled))
        require(command(app, compiler, "run", "--", *args) == b"services-ok", "run")
        binary = app / "build" / ("services" + compiler.suffix)
        start = time.monotonic()
        require(command(app, binary, *args) == b"services-ok", "direct replay")
        print("PASS CLI loopback", binary.stat().st_size, "bytes, replay ms",
              round(1000 * (time.monotonic() - start), 1), flush=True)
        loaded(app, binary, args, b"services-ok")
        source = app / "network.meo"
        source.write_text(code)
        audit(compiler, app, source, sanitize, b"services-ok", args)
        runs = 4 if sys.platform == "darwin" or sys.platform.startswith("linux") else 3
        require(len(plain.uploads) == runs, plain.uploads)
        print("20 kB server read KiB/s (run, replay, optional loader trace, audit)",
              [round(value / 1024, 1) for value in plain.uploads], flush=True)
        require(plain.prefixes == [b"A"] * runs, ("unexpected upload replay", plain.prefixes))
        require(plain.closes == secure.closes == [True] * runs, (plain.closes, secure.closes))
        if os.name != "nt":
            audit(compiler, app, FIX / "rejected.meo", sanitize, b"rejected", args[:2])
            standalone(compiler, root, app / "local.pem", *args[:2])
            declarations = app / "faults.h"
            declarations.write_text("#include <stdint.h>\nvoid phase24Arm(int64_t);\n")
            audit(compiler, app, FIX / "faults.meo", sanitize, b"retry-ok", args[:1],
                  flags=["-DMEO_HTTP_FAULT_TEST"], headers=[declarations])
    source = app / "protocol.meo"
    source.write_text(protocol + '\nvoid main() { protocol(); print("ok"); }\n')
    audit(compiler, app, source, sanitize, b"ok", deny=(1, 3, 7, 12, 20, 42))
    for name, expected, flags in [
        ("async_capacity", b"capacity available", ["MEO_CAPACITY_PROBE"]),
        ("async_backend", b"backend complete", ["ASYNC_BACKEND_PROBE", "MEO_SHUTDOWN_WARNING_MS=150",
            "MEO_IO_LIMIT_PROBE", "MEO_IO_WORKERS=1", "MEO_IO_ISOLATE_REQUESTS=2", "MEO_IO_ISOLATE_BYTES=4"]),
    ]:
        audit(compiler, app, HERE / (name + ".meo"), sanitize, expected, headers=[HERE / (name + ".h")],
              flags=["-D" + flag for flag in flags + ["MEO_IO_REQUESTS=4", "MEO_IO_BYTES=8"]])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--loopback", action="store_true")
    mode.add_argument("--offline", action="store_true")
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    opts = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="network ") as tmp:
        if opts.offline:
            offline(opts.compiler.resolve(strict=True), Path(tmp).resolve(), opts.sanitize, opts.baseline)
        else:
            test(opts.compiler.resolve(strict=True), Path(tmp).resolve(), opts.sanitize)
