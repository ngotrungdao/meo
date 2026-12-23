"""Exercise typed native.readiness without any socket operations."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

from run_runtime_cases import audit_allocations

FIXTURES = Path(__file__).resolve().parents[1] / "fixtures"
EXPECTED = "9\n1\n2\n3\n42\n5\n4\ncancel\n9"
CONTRACT = """
provider signal_provider;
owner Signal;
open Signal empty() signal_empty;
openWait Signal waitFor(int64, bool, string) signal_create;
query Signal value signal_value;
close Signal close;
"""


def check(root, compiler, cc, baseline, sanitize):
    tool = Path(shutil.copy2(compiler, root))
    library = root / "stdlib"
    shutil.copytree(compiler.parent / "stdlib", library)
    catalog = library / "providers.toml"
    revision = next(s for s in catalog.read_text().splitlines() if s.startswith("stdlib_revision"))
    with catalog.open("a") as output:
        output.write('signal = "all"\n')
    package = library / "signal"
    entry = package / "src/signal"
    entry.mkdir(parents=True)
    (entry / "api.vo4").write_text(
        "module signal; public exception SignalError { string v_label; int64 v_code; } "
        "void raiseRuntimeError(string v_label, int64 v_detail) { throw SignalError(v_label, v_detail); }")
    shutil.copyfile(FIXTURES / "ready_signal.h", package / "signal.h")
    manifest = package / "vo4.toml"
    config = (f'[package]\nname="signal"\nkind="library"\n{revision}\n'
              f'[native]\nsource="signal.h"\nreadiness="""{CONTRACT}"""\n')
    manifest.write_text(config)
    app = root / "app"
    app.mkdir()
    source, generated = app / "main.vo4", root / "program.c"
    good = (FIXTURES / "ready_signal.vo4").read_text()
    generated.write_bytes(b"preserve")

    def emit(text, rejected=False):
        before = generated.read_bytes()
        source.write_text(text)
        run = subprocess.run([tool, "--emit-c", source, generated], capture_output=True, text=True, timeout=30)
        if rejected:
            assert run.returncode == 1 and run.stderr and generated.read_bytes() == before, run
            return run.stderr
        assert run.returncode == 0, run.stderr

    if baseline:
        error = emit(good, True)
        assert "symbol" in error or "name" in error or "identifier" in error, error
        print("PASS old compiler rejected typed metadata", error.strip())
        return
    emit(good)
    code = generated.read_bytes()
    assert b"signal_create" in code and b"voNet" not in code and b"WSAStartup(" not in code
    exe = root / "signal.exe"
    flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if sanitize else []
    subprocess.run([cc, "-std=c99", *flags, "-DVO4_RUNTIME_VALIDATE", "-DVO4_COUNT_ATTEMPTS",
                    "-I", root, FIXTURES / "allocation_probe.c", "-lm", "-o", exe], check=True)

    def probe(*args):
        run = subprocess.run([exe, *map(str, args)], cwd=root, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=12, text=True)
        output = run.stdout
        if sanitize:
            output = re.sub(r"(?m)^==\d+==WARNING: ASan doesn't fully support makecontext/swapcontext "
                            r"functions and may produce false positives in some cases!\n", "", output)
        return run.returncode, output.strip()

    result = probe()
    assert result == (0, EXPECTED), result
    audit_allocations("ready_signal", probe, EXPECTED)
    for replacement in ["", "42, true", "true, true, \"abc\"", "42, true, \"abc\", 1, 2",
                        "42, true, \"abc\", false"]:
        emit(good.replace("first(), second(), third(), 5000", replacement), True)
    snippet = 'module app; import std.signal as sig; void main() { BODY }'
    call = 'sig.waitFor(42, true, "abc", 5000);'
    diagnostic = emit(snippet.replace("BODY", call), True)
    assert "initializer" in diagnostic, diagnostic
    diagnostic = emit(snippet.replace("BODY", "atomic { sig.Signal s_local = " + call + " }"), True)
    assert "atomic" in diagnostic, diagnostic
    manifest.write_text(config.replace("int64, bool", "NativeBuffer, bool"))
    assert "int64, bool or string" in emit(good, True)
    print("PASS typed arguments, direct construction, timeout, cancellation, disarm and release")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), args.compiler.resolve(), args.cc.resolve(), args.baseline, args.sanitize)
