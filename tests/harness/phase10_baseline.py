"""Freeze the 10.1 boundary workload, generated C, diagnostics and measurements."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
from time import perf_counter

from check_ready_factory import EXPECTED, FIXTURES, stage_signal
from run_runtime_cases import audit_allocations
from verify_phase9 import measure


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def audit_saved(cc, saved):
    """Sweep the recorded programs separately from timing runs."""
    report = json.loads((saved / "report.json").read_text())
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        exe = root / "probe.exe"

        def probe(*args):
            result = subprocess.run([exe, *map(str, args)], cwd=root, text=True,
                                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
            return result.returncode, result.stdout.strip()

        expected = {"console": "ABC", "unicode": "", "signal": EXPECTED,
                    "tcp": "cancelled\n8388608\n117\n8388608"}
        for name, row in report["cases"].items():
            source = saved / (name + ".c")
            assert digest(source) == row["sha256"], name
            if not row["attempts"]:
                continue
            shutil.copyfile(source, root / "program.c")
            libs = ["-lws2_32"] if sys.platform == "win32" and name == "tcp" else []
            subprocess.run([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-DVO4_COUNT_ATTEMPTS",
                            *(["-DVO4_TCP_PROBE"] if name == "tcp" else []), "-I", root,
                            FIXTURES / "allocation_probe.c", "-lm", *libs, "-o", exe], check=True)
            audit_allocations(name, probe, expected[name])


def run(tool, cc, saved):
    library = tool.parent / "stdlib"
    files = sorted(p for p in library.rglob("*") if p.is_file())
    manifest = "".join(f"{digest(p)}  {p.relative_to(library).as_posix()}\n" for p in files)
    saved.mkdir(parents=True, exist_ok=True)
    (saved / "library.sha256").write_bytes(manifest.encode())
    report = dict(compiler=digest(tool), library=digest(saved / "library.sha256"),
                  clang=subprocess.check_output([cc, "--version"], text=True).splitlines()[0],
                  python=sys.version.split()[0], cases={})
    print(json.dumps(report), flush=True)
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        app = root / "app"
        app.mkdir()
        source = app / "main.vo4"
        out = root / "program.c"
        exe = root / "program.exe"
        if sys.platform == "linux":
            local = root / "local"
            local.mkdir()
            shutil.copytree(library, local / "stdlib")
            tool = Path(shutil.copy2(tool, local))
        signal = root / "signal"
        signal.mkdir()
        signal_tool, _, _ = stage_signal(signal, tool)
        tcp = (FIXTURES / "modules/tcp_flow/main.vo4").read_text().replace("module tcp_flow;", "module app;")
        tcp = tcp.replace("    print(await s_send);", "    print(await s_send);\n    s_peer.close(); s_server.close();")
        unicode = ('exception Wrong {} void main() { if ("abc".toUpper() != "ABC" || '
                   '!"Hello".equalFold("HELLO") || "I".toLowerLocale("tr").byteLength() != 2 || '
                   '"e\u0301".normalizeNFC() != "\u00e9") { throw Wrong(); } }')
        network = ["voNetListen", "voNetConnect", "voNetPort", "voNetAccept", "voNetRead",
                   "voNetWrite", "vo_ready_close(", "voNetRelease"]
        tables = ["vo_text_to_upper(", "vo_text_equal_fold(", "vo_text_lower_locale(", "vo_text_nfc("]
        for name, body, expected, required in [
            ("empty", "void main() {}", "", []),
            ("storage", 'void main() { string v_s = "abc"; int64 v_n = v_s.byteLength(); }', "", ["vo_string_byte_length("]),
            ("console", 'import std.console { print }; void main() { print("ABC"); }', "ABC", ["vo4ConsoleWrite"]),
            ("unicode", unicode, "", tables),
            ("tcp", tcp, "cancelled\n8388608\n117\n8388608", network),
            ("signal", (FIXTURES / "ready_signal.vo4").read_text(), EXPECTED, ["signal_create", "signal_release", "vo_ready_close("]),
        ]:
            source.write_text(body if body.startswith("module ") else "module app;\n" + body, encoding="utf8")
            compiler = signal_tool if name == "signal" else tool
            emit = [compiler, "--emit-c", source, out]
            libs = ["-lm"] + (["-lws2_32"] if name == "tcp" and sys.platform == "win32" else [])
            samples = []
            for trial in range(3):
                ms, peak = measure(emit)
                code = out.read_text(encoding="utf8")
                for symbol in network + tables + ["signal_create", "signal_release", "vo_text_title_words("]:
                    assert (symbol in code) == (symbol in required), (name, symbol)
                assert all(s in code for s in required), name
                link, _ = measure([cc, "-std=c99", out, *libs, "-o", exe])
                start = perf_counter()
                result = subprocess.run([exe], text=True, capture_output=True, timeout=30, check=True)
                runtime = round(1000 * (perf_counter() - start), 2)
                assert result.stdout.strip() == expected and not result.stderr, result
                samples.append([ms, link, runtime, peak])
            shutil.copyfile(out, saved / (name + ".c"))
            shutil.copyfile(source, saved / (name + ".vo4"))
            subprocess.run([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-DVO4_COUNT_ATTEMPTS",
                            *(["-DVO4_TCP_PROBE"] if name == "tcp" else []), "-I", root,
                            FIXTURES / "allocation_probe.c", *libs, "-o", exe.with_name("probe.exe")], check=True)
            probe = subprocess.run([exe.with_name("probe.exe"), "count"], capture_output=True,
                                   text=True, timeout=30, check=True)
            match = re.fullmatch(r"allocation attempts (\d+)\s*", probe.stderr)
            assert match and probe.stdout.strip() == expected, probe
            bad = {"tcp": 'import std.net; void main() { net.TcpListener s_a = net.listen("::1", 0); net.TcpListener s_b = s_a; }',
                   "signal": 'import std.signal as sig; void main() { sig.waitFor(42, true, "abc", 5000); }',
                   "unicode": 'void main() { "a".normalizeNFC(1); }',
                   "console": 'import std.console; void main() { console.write(false); }',
                   "storage": 'void main() { "a".byteLength(1); }',
                   "empty": "void main( {"}[name]
            source.write_text("module app;\n" + bad)
            before = digest(out)
            rejected = subprocess.run(emit, capture_output=True, text=True, timeout=30)
            assert rejected.returncode == 1 and "main.vo4:2:" in rejected.stderr and digest(out) == before, rejected
            diagnostic = rejected.stderr.split("main.vo4:2:")[-1].strip()
            row = dict(zip(["emit_ms", "link_ms", "runtime_ms", "peak_KiB"], map(median, zip(*samples))))
            row.update(c_bytes=out.stat().st_size, exe_bytes=exe.stat().st_size, attempts=int(match[1]),
                       rejection="main.vo4:2: " + diagnostic, sha256=before)
            report["cases"][name] = row
            print("PASS", name, row, flush=True)
        (saved / "report.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("compiler", "cc", "save"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--audit-saved", action="store_true", help="Sweep previously saved C without retiming")
    args = parser.parse_args()
    if args.audit_saved:
        audit_saved(args.cc.resolve(), args.save.resolve())
    else:
        run(args.compiler.resolve(), args.cc.resolve(), args.save.resolve())
