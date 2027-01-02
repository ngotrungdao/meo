"""Freeze the 10.1 boundary workload, generated C, diagnostics and measurements."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import re
import shutil
from statistics import median
import subprocess
import sys
import tempfile
from time import perf_counter

from tests.concurrency.tasks.check_ready_factory import EXPECTED, FIXTURES, stage_signal
from tests.runtime.cases.run_runtime_cases import audit_allocations
from tests.compiler.analysis.compare_distributions import measure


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

        expected = {"repeat": "", "count": "", "text": "2", "console": "ABC", "unicode": "", "signal": EXPECTED,
                    "tcp": "cancelled\n8388608\n117\n8388608"}
        for name, row in report["cases"].items():
            source = saved / (name + ".c")
            assert digest(source) == row["sha256"], name
            if not row["attempts"]:
                continue
            shutil.copyfile(source, root / "program.c")
            libs = ["-lws2_32"] if sys.platform == "win32" and name == "tcp" else []
            subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                            *(["-DMEO_TCP_PROBE"] if name == "tcp" else []), "-I", root,
                            FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", *libs, "-o", exe], check=True)
            audit_allocations(name, probe, expected[name])


def sanitize_saved(cc, saved):
    """Run the recorded programs outside the measurement window."""
    if sys.platform not in ("darwin", "linux"):
        raise RuntimeError("Saved sanitizer checks require Linux or macOS")
    mac = sys.platform == "darwin"
    env = dict(os.environ, ASAN_OPTIONS=f"detect_leaks={int(not mac)}:halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1")
    report = json.loads((saved / "report.json").read_text())
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "program"
        for name, row in report["cases"].items():
            source = saved / (name + ".c")
            assert digest(source) == row["sha256"], name
            build = [cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", source, "-lm", "-o", exe]
            subprocess.run([*build, "-fsanitize=address,undefined", "-fno-omit-frame-pointer"], check=True)
            subprocess.run([exe], check=True, timeout=60, env=env)
            if mac:
                subprocess.run(build, check=True)
                result = subprocess.run(["leaks", "--atExit", "--", exe], check=True,
                                        capture_output=True, text=True, timeout=60)
                assert "0 leaks for 0 total leaked bytes" in result.stdout + result.stderr, result
            print("PASS sanitizer and leak check", name, flush=True)


def compare_saved(reference, tool, cc, saved, identical=False):
    """Alternate matched builds at one installation path outside validation runs."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        tools, libraries = [], []
        for i, compiler in enumerate((reference, tool)):
            tools.append(Path(shutil.copy2(compiler, root / (str(i) + compiler.suffix))))
            libraries.append(shutil.copytree(compiler.parent / "stdlib", root / f"lib{i}"))
        active = root / "stdlib"
        (root / "app").mkdir()
        for name, expected in (("unicode", ""), ("tcp", "cancelled\n8388608\n117\n8388608")):
            source = Path(shutil.copy2(saved / (name + ".meo"), root / "app" / "main.meo"))
            flags = ["-lws2_32"] if name == "tcp" and sys.platform == "win32" else []
            times = {k: [[], []] for k in ("emit", "link", "run")}
            codes = {}
            for pair in range(14):
                for i in (pair % 2, 1 - pair % 2):
                    out, exe = root / f"{i}.c", root / f"app{i}.exe"
                    out.unlink(missing_ok=True)
                    libraries[i].rename(active)
                    emit, _ = measure([tools[i], "--emit-c", source, out])
                    active.rename(libraries[i])
                    code = out.read_bytes()
                    assert codes.setdefault(i, code) == code, name
                    if pair >= 2:
                        times["emit"][i].append(emit)
                    if pair < 5:
                        link, _ = measure([cc, "-std=c99", out, "-lm", *flags, "-o", exe])
                        if pair >= 2:
                            times["link"][i].append(link)
                    start = perf_counter()
                    result = subprocess.run([exe], text=True, capture_output=True, timeout=30, check=True)
                    elapsed = 1000 * (perf_counter() - start)
                    assert result.stdout.strip() == expected and not result.stderr, result
                    if pair >= 2:
                        times["run"][i].append(elapsed)
            if identical or name == "unicode":
                assert codes[0] == codes[1], f"{name} emission changed"
                print("PASS identical C", name, len(codes[0]), flush=True)
            for stage, (before, after) in times.items():
                delta = [b - a for a, b in zip(before, after)]
                print(name, stage, *[round(median(s), 3) for s in (before, after, delta)],
                      sum(x < 0 for x in delta), len(delta), flush=True)


def run(tool, cc, saved, text=False):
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
        source = app / "main.meo"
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
        tcp = (FIXTURES / "language/modules/projects/tcp_flow/main.meo").read_text().replace("module tcp_flow;", "module app;")
        tcp = tcp.replace("    print(await sendOwner);", "    print(await sendOwner);\n    peerOwner.close(); server.close();")
        unicode = ('exception Wrong {} void main() { if ("abc".toUpper() != "ABC" || '
                   '!"Hello".equalFold("HELLO") || "I".toLowerLocale("tr").byteLength() != 2 || '
                   '"e\u0301".normalizeNFC() != "\u00e9") { throw Wrong(); } }')
        network = ["meoNetListen", "meoNetConnect", "meoNetPort", "meoNetAccept", "meoNetRead",
                   "meoNetWrite", "meo_ready_close(", "meoNetRelease"]
        tables = ["meo_text_to_upper(", "meo_text_equal_fold(", "meo_text_lower_locale(", "meo_text_nfc("]
        cases = [
            ("empty", "void main() {}", "", []),
            ("storage", 'void main() { string s = "abc"; int64 nValue = s.byteLength(); }', "", ["meo_string_byte_length("]),
            ("console", 'import std.console { print }; void main() { print("ABC"); }', "ABC", ["meoConsoleWrite"]),
            ("unicode", unicode, "", tables),
            ("tcp", tcp, "cancelled\n8388608\n117\n8388608", network),
            ("signal", (FIXTURES / "concurrency/tasks/providers/ready_signal.meo").read_text(), EXPECTED, ["signal_create", "signal_release", "meo_ready_close("]),
        ]
        if text:
            from tests.runtime.profiling.profile_packages import profile_cases
            # Empty and console already cover the empty and literal controls.
            cases.extend((name, body, output.decode(), [])
                         for name, (body, output) in profile_cases(text=True).items()
                         if name not in ("empty", "literal"))
        for name, body, expected, required in cases:
            source.write_text(body if body.startswith("module ") else "module app;\n" + body, encoding="utf8")
            compiler = signal_tool if name == "signal" else tool
            emit = [compiler, "--emit-c", source, out]
            libs = ["-lm"] + (["-lws2_32"] if name == "tcp" and sys.platform == "win32" else [])
            samples = []
            for trial in range(3):
                ms, peak = measure(emit)
                code = out.read_text(encoding="utf8")
                for symbol in network + tables + ["signal_create", "signal_release", "meo_text_title_words("]:
                    assert (symbol in code) == (symbol in required), (name, symbol)
                assert all(s in code for s in required), name
                link, _ = measure([cc, "-std=c99", out, *libs, "-o", exe])
                start = perf_counter()
                result = subprocess.run([exe], text=True, capture_output=True, timeout=30, check=True)
                runtime = round(1000 * (perf_counter() - start), 2)
                assert result.stdout.strip() == expected and not result.stderr, result
                samples.append([ms, link, runtime, peak])
            shutil.copyfile(out, saved / (name + ".c"))
            shutil.copyfile(source, saved / (name + ".meo"))
            subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                            "-DMEO_REPORT_LIVE_BYTES",
                            *(["-DMEO_TCP_PROBE"] if name == "tcp" else []), "-I", root,
                            FIXTURES / "memory/allocations/providers/allocation_probe.c", *libs, "-o", exe.with_name("probe.exe")], check=True)
            probe = subprocess.run([exe.with_name("probe.exe"), "count"], capture_output=True,
                                   text=True, timeout=30, check=True)
            match = re.fullmatch(r"peak (\d+) final 0\s+allocation attempts (\d+)\s*", probe.stderr)
            assert match and probe.stdout.strip() == expected, probe
            bad = {"repeat": 'void main() { "abc".repeat(); }',
                   "count": 'void main() { "abc".count(); }',
                   "text": 'void main() { "abc".repeat(2).count(); }',
                   "tcp": 'import std.net; void main() { own net.TcpListener aOwner = net.listen("::1", 0); own net.TcpListener bOwner = aOwner; }',
                   "signal": 'import std.signal as sig; void main() { sig.waitFor(42, true, "abc", 5000); }',
                   "unicode": 'void main() { "a".normalizeNFC(1); }',
                   "console": 'import std.console; void main() { console.write(false); }',
                   "storage": 'void main() { "a".byteLength(1); }',
                   "empty": "void main( {"}[name]
            source.write_text("module app;\n" + bad)
            before = digest(out)
            rejected = subprocess.run(emit, capture_output=True, text=True, timeout=30)
            assert rejected.returncode == 1 and "main.meo:2:" in rejected.stderr and digest(out) == before, rejected
            diagnostic = rejected.stderr.split("main.meo:2:")[-1].strip()
            row = dict(zip(["emit_ms", "link_ms", "runtime_ms", "peak_KiB"], map(median, zip(*samples))))
            row.update(c_bytes=out.stat().st_size, exe_bytes=exe.stat().st_size, attempts=int(match[2]),
                       peak_live_bytes=int(match[1]), final_live_bytes=0,
                       rejection="main.meo:2: " + diagnostic, sha256=before)
            report["cases"][name] = row
            print("PASS", name, row, flush=True)
        (saved / "report.json").write_text(json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("compiler", "cc", "save"):
        parser.add_argument("--" + arg, required=True, type=Path)
    parser.add_argument("--text", action="store_true", help="Include L8.6 repeat, count and combined cases")
    checks = parser.add_mutually_exclusive_group()
    checks.add_argument("--sanitize-saved", action="store_true", help="Run POSIX sanitizer and leak checks")
    checks.add_argument("--audit-saved", action="store_true", help="Sweep previously saved C without retiming")
    checks.add_argument("--compare-saved", type=Path, metavar="REFERENCE",
                        help="Pair Unicode and TCP runs with an earlier compiler and its own library")
    parser.add_argument("--identical", action="store_true", help="Require identical TCP C in paired runs")
    args = parser.parse_args()
    if args.identical and not args.compare_saved:
        parser.error("--identical requires --compare-saved")
    if args.compare_saved:
        compare_saved(args.compare_saved.resolve(), args.compiler.resolve(), args.cc.resolve(), args.save.resolve(),
                      args.identical)
    elif args.sanitize_saved:
        sanitize_saved(args.cc.resolve(), args.save.resolve())
    elif args.audit_saved:
        audit_saved(args.cc.resolve(), args.save.resolve())
    else:
        run(args.compiler.resolve(), args.cc.resolve(), args.save.resolve(), args.text)
