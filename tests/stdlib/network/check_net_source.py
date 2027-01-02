"""Compare independent legacy and source builds of identical TCP callers."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import shutil
import subprocess
import sys
import tempfile

FIXTURES = TESTS
LISTEN = 'own n.TcpListener listener = n.listen("127.0.0.1", 0); '
CONNECT = 'own n.TcpStream peerOwner = n.connectAsync("127.0.0.1", 1); '
BUFFER = 'own NativeBuffer bufOwner = new NativeBuffer(2); '
CASES = {
    "": "",
    LISTEN + "listener.close();": "Listen",
    LISTEN + "listener.localPort();": "Listen Port",
    LISTEN + "own n.TcpStream peerOwner = listener.acceptAsync();": "Listen Accept",
    CONNECT + "peerOwner.close();": "Connect",
    CONNECT + BUFFER + "peerOwner.readAsync(bufOwner, 0, 1);": "Connect Read",
    CONNECT + BUFFER + "peerOwner.writeAsync(bufOwner, 0, 1);": "Connect Write",
}
CALLBACKS = "Listen Port Accept Connect Read Write Release".split()


def compare(root, compiler, cc, label, sanitize, leaks):
    app = root / "net_identity"
    app.mkdir(exist_ok=True)
    source = app / "main.meo"
    code = root / "program.c"
    command = [compiler, "--emit-c", source, code]
    outputs = []
    for body, names in CASES.items():
        source.write_text('module net_identity; import std.net as n;\nvoid main() { ' + body + ' }\n')
        subprocess.run(command, check=True)
        data = code.read_bytes()
        selected = {name for name in CALLBACKS if ("meoNet" + name).encode() in data}
        wanted = set(names.split()) | ({"Release"} if names else set())
        assert selected == wanted, (body, selected, wanted)
        outputs.append(data)
    caller = (FIXTURES / "language/modules/projects/net_identity/main.meo").read_text()
    source.write_text(caller)
    subprocess.run(command, check=True)
    good = code.read_bytes()
    outputs.append(good)
    for call, invalid, line in (("localPort()", "localPort(1)", 8),
                                ("acceptAsync(5000)", "acceptAsync(true)", 17),
                                ("acceptAsync(5000)", "unknown()", 17)):
        source.write_text(caller.replace(call, invalid, 1))
        result = subprocess.run(command, capture_output=True, text=True)
        error = result.stdout + result.stderr
        assert result.returncode and f"main.meo:{line}: " in error, error
        if invalid == "unknown()":
            assert "TcpStream requires a direct factory initializer" in error, error
        assert code.read_bytes() == good
        outputs.append(error)
    exe = root / (label + ".exe")
    libs = ["-lws2_32"] if sys.platform == "win32" else []
    build = [cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", code, "-lm", *libs, "-o", exe]
    if sanitize:
        build.extend(["-fsanitize=address,undefined", "-fno-omit-frame-pointer"])
    subprocess.run(build, check=True)
    if leaks:
        plain = root / (label + "-plain")
        subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", code, "-lm",
                        "-o", plain], check=True)
        report = subprocess.run(["leaks", "--atExit", "--", plain], capture_output=True,
                                text=True, check=True, timeout=30)
        assert "0 leaks for 0 total leaked bytes" in report.stdout + report.stderr
    lines = subprocess.check_output([exe], text=True, timeout=20).splitlines()
    assert lines[:2] == ["true", "bind"] and int(lines[2]) != 0, lines
    assert lines[3] == "localPort" and int(lines[4]) != 0, lines
    assert lines[5:] == ["1", "1", "71", "0"], lines
    print(label, lines, flush=True)
    # Force an uncaught error to check the runtime trace points to the caller.
    source.write_text('module net_identity; import builtin.net as n;\nvoid main() {\n'
                      '    own n.TcpListener badOwner = n.listen("invalid", 0);\n}\n')
    subprocess.run(command, check=True)
    outputs.append(code.read_bytes())
    trace_exe = root / (label + "-trace.exe")
    build[build.index(exe)] = trace_exe
    subprocess.run(build, check=True)
    trace = subprocess.run([trace_exe], text=True, capture_output=True, timeout=20)
    message = trace.stdout + trace.stderr
    assert trace.returncode == 1 and "main.meo:3" in message and "NetworkError" in message, trace
    outputs.append([line for line in message.splitlines() if "main.meo" in line])
    return outputs, lines


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--leaks", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        compiler = Path(shutil.copy2(args.compiler.resolve(), root))
        library = shutil.copytree(args.compiler.resolve().parent / "stdlib", root / "stdlib")
        manifest = library / "net/meo.toml"
        ready = library / "net/src/net/ready.meo"
        config = manifest.read_text()
        assert "readiness" not in config
        common = root, compiler, args.cc.resolve()
        source = compare(*common, "source", args.sanitize, args.leaks)
        ready.unlink()
        manifest.write_text(config + (FIXTURES / "stdlib/network/net_legacy.toml").read_text())
        legacy = compare(*common, "manifest", args.sanitize, args.leaks)
        assert source == legacy, "TCP C, diagnostics or output differ"
        print("PASS nine TCP emissions, callback selection, diagnostics and cross-import errors")


if __name__ == "__main__":
    main()
