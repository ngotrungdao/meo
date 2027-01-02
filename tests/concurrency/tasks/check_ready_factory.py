"""Exercise typed native.readiness without any socket operations."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import re
import shutil
import subprocess
import tempfile

from tests.runtime.cases.run_runtime_cases import audit_allocations

FIXTURES = TESTS
EXPECTED = "9\n1\n2\n3\n42\n5\n4\ncancel\n9"
CONTRACT = """
provider signal_provider;
owner Signal;
open Signal empty() signal_empty;
openWait Signal waitFor(int64, bool, string) signal_create;
query Signal value signal_value;
close Signal close;
"""


def stage_signal(root, compiler):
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
    (entry / "api.meo").write_text(
        "module signal; public exception SignalError { string labelValue; int64 codeValue; } "
        "void raiseRuntimeError(string labelValue, int64 detail) { throw SignalError(labelValue, detail); }")
    shutil.copyfile(FIXTURES / "concurrency/tasks/providers/ready_signal.h", package / "signal.h")
    manifest = package / "meo.toml"
    config = (f'[package]\nname="signal"\nkind="library"\n{revision}\n'
              f'[native]\nsource="signal.h"\nreadiness="""{CONTRACT}"""\n')
    manifest.write_text(config)
    return tool, manifest, config


def check_ledger(root, cc):
    # A silent or disabled ledger cannot count as a successful cleanup run.
    probe = root / "ledger.exe"
    subprocess.run([cc, "-std=c99", "-DALLOCATION_PROBE_SELF_TEST", FIXTURES / "memory/allocations/providers/allocation_probe.c",
                    "-o", probe], check=True)
    subprocess.run([probe], check=True, timeout=10)
    negative = subprocess.run([probe, "leak"], capture_output=True, text=True, timeout=10)
    if negative.returncode != 98 or "1 blocks, 7 bytes live" not in negative.stderr:
        raise RuntimeError(f"allocation ledger missed the intentional leak: {negative}")
    print("PASS ledger rejects intentional leak", flush=True)


def run_signal(root, cc, sanitize, name, expected=EXPECTED, sweep=True, leaks=False):
    exe = root / "signal.exe"
    flags = ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"] if sanitize else []
    subprocess.run([cc, "-std=c99", *flags, "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                    "-I", root, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe], check=True)

    def probe(*args):
        run = subprocess.run([exe, *map(str, args)], cwd=root, stdout=subprocess.PIPE,
                             stderr=subprocess.STDOUT, timeout=12, text=True)
        output = run.stdout
        if sanitize:
            output = re.sub(r"(?m)^==\d+==WARNING: ASan doesn't fully support makecontext/swapcontext "
                            r"functions and may produce false positives in some cases!\n", "", output)
        return run.returncode, output.strip()

    result = probe()
    assert result == (0, expected), result
    if sweep:
        audit_allocations(name, probe, expected)
    if leaks:
        plain = root / "plain"
        subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", root / "program.c",
                        "-lm", "-o", plain], check=True)
        report = subprocess.run(["leaks", "--atExit", "--", plain], capture_output=True,
                                text=True, timeout=30, check=True)
        assert "0 leaks for 0 total leaked bytes" in report.stdout + report.stderr, report
        print("PASS", name, "leaks", flush=True)


def check(root, compiler, cc, baseline, sanitize, leaks=False):
    tool, manifest, config = stage_signal(root, compiler)
    app = root / "app"
    app.mkdir()
    source, generated = app / "main.meo", root / "program.c"
    good = (FIXTURES / "concurrency/tasks/providers/ready_signal.meo").read_text()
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
    check_ledger(root, cc)
    emit(good)
    code = generated.read_bytes()
    assert b"signal_create" in code and b"meoNet" not in code and b"WSAStartup(" not in code
    run_signal(root, cc, sanitize, "ready_signal", leaks=leaks)
    for replacement in ["", "42, true", "true, true, \"abc\"", "42, true, \"abc\", 1, 2",
                        "42, true, \"abc\", false"]:
        emit(good.replace("first(), second(), third(), 5000", replacement), True)
    snippet = 'module app; import std.signal as sig; void main() { BODY }'
    call = 'sig.waitFor(42, true, "abc", 5000);'
    diagnostic = emit(snippet.replace("BODY", call), True)
    assert "initializer" in diagnostic, diagnostic
    diagnostic = emit(snippet.replace("BODY", "atomic { own sig.Signal local = " + call + " }"), True)
    assert "atomic" in diagnostic, diagnostic
    manifest.write_text(config.replace("int64, bool", "NativeBuffer, bool"))
    assert "int64, bool or string" in emit(good, True)
    manifest.write_text(config)
    stress = (FIXTURES / "concurrency/tasks/runtime/ready_stress.meo").read_text()
    emit(stress)
    stress_control = generated.read_bytes()
    check_source(root, manifest, config, good, code, emit, generated, cc, sanitize, leaks)
    emit(stress)
    assert generated.read_bytes() == stress_control
    # Meo forbids capturing this owner. Close from the runtime between
    # registration and parking to exercise the otherwise inaccessible race.
    wait = "int ready = meo_io_wait_ready(watch.interest.id, deadline);"
    for rounds in (1, 32):
        emit(stress.replace("< 32", f"< {rounds}"))
        text = generated.read_text(encoding="utf8")
        assert wait in text and "meo_providers[i]->drain();" in text
        text = text.replace(wait, "if (target->handle == 13) meo_ready_close(target); " + wait, 1)
        # Require all planned cycles on the successful stress run. Injected
        # failures can stop earlier, but must still leave balanced counters.
        totals = ("if (signal_acquired != 225 || signal_arms != 160) abort();" if rounds == 32 else "")
        text = text.replace("meo_providers[i]->drain();", "{ meo_providers[i]->drain(); "
                            "if (meo_io_pending || meo_io_requests || meo_io_buffer_bytes) abort(); " + totals + " }")
        generated.write_text(text, encoding="utf8")
        run_signal(root, cc, sanitize, f"ready_stress_{rounds}", "9", rounds == 1, leaks)
    print("PASS 32 cycles of stale events, partial arm, concurrent close, release failure and cancellation")
    print("PASS typed arguments, direct construction, timeout, cancellation, disarm and release")


def check_source(root, manifest, config, good, control, emit, generated, cc, sanitize, leaks):
    package = manifest.parent
    header = package / "signal.h"
    original = header.read_bytes()
    unit = package / "src/signal/ready.meo"
    block = (FIXTURES / "concurrency/tasks/runtime/ready_source.meo").read_text()
    unit.write_text(block)
    manifest.write_text(config)
    error = emit(good, True)
    assert "duplicate native.readiness provider" in error and "ready.meo:3:" in error, error
    manifest.write_text(config.split("readiness=")[0])
    emit(good)
    assert generated.read_bytes() == control, "manifest/source C mismatch"
    run_signal(root, cc, sanitize, "ready_source", leaks=leaks)
    for old, new, line, message in [
        ("owner Signal;", "owner Signal; owner Signal;", 4, "duplicate native.readiness owner"),
        ("query Signal", "query Missing", 7, "unknown native.readiness owner"),
        ("bool, string", "NativeBuffer, string", 6, "int64, bool or string"),
        ("close Signal close", "close Signal value", 8, "duplicate native.readiness operation"),
        ("signal_value;", "int;", 7, "portable"),
    ]:
        unit.write_text(block.replace(old, new))
        diagnostic = emit(good, True)
        assert message in diagnostic and f"ready.meo:{line}:" in diagnostic, diagnostic
    unit.write_text(block + block[block.index("extern"):])
    assert "duplicate native.readiness provider" in emit(good, True)
    unit.write_text(block)
    for bad in [
        "weak sig.Signal aView = sig.empty();",
        "own sig.Signal aOwner = sig.empty(); own sig.Signal bOwner = aOwner;",
        "own sig.Signal aOwner = sig.empty(); own Task<void> t = async { aOwner.value(); };",
        "own sig.Signal aOwner = sig.waitFor(42, true, 0);",
        "atomic { own sig.Signal aOwner = sig.waitFor(42, true, \"abc\"); }",
        "own List<sig.Signal> badOwner = new List<sig.Signal>();",
    ]:
        error = emit("module app; import std.signal as sig; void main() {\n" + bad + "\n}", True)
        assert "main.meo:2:" in error, error
    # Own-module forward references, selective imports and contextual names.
    unit.write_text("module signal;\nvoid localTest() { own Signal oneOwner = empty(); oneOwner.close(); }\n"
                    "int64 readiness() { return 1; }\n/* extern \"C\" readiness { */\n" +
                    block[block.index("extern"):])
    emit("module app; import std.signal { Signal, empty }; void main() { own Signal aOwner = empty(); aOwner.close(); }")
    unit.write_text(block)
    header.write_bytes(original.replace(b"call->created = 9;", b"call->created = 12;"))
    emit(good)
    assert b"call->created = 12;" in generated.read_bytes()
    header.write_bytes(original)
    emit(good)
    assert generated.read_bytes() == control
    print("PASS readiness source parity, diagnostics, replacement and restoration")


if __name__ == "__main__":
    if not __debug__:
        raise RuntimeError("readiness verification requires assertions")
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--leaks", action="store_true", help="Check separate macOS binaries with leaks")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        check(Path(directory), args.compiler.resolve(), args.cc.resolve(), args.baseline, args.sanitize, args.leaks)
