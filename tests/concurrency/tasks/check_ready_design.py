"""Compare the manifest Signal control and the V1 local registration prototype."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
from statistics import median
import subprocess
import tempfile
from time import perf_counter

from tests.concurrency.tasks.check_ready_factory import FIXTURES, stage_signal, run_signal


def check(root, compiler, cc, sanitize, leaks=False):
    tool, manifest, config = stage_signal(root, compiler)
    app = root / "app"
    app.mkdir()
    source, generated = app / "main.meo", root / "program.c"

    def emit(body, reject=None):
        source.write_text(body)
        before = generated.read_bytes() if generated.exists() else None
        start = perf_counter()
        result = subprocess.run([tool, "--emit-c", source, generated], capture_output=True, text=True, timeout=30)
        elapsed = 1000 * (perf_counter() - start)
        if reject:
            assert result.returncode == 1 and generated.read_bytes() == before, result
            assert "main.meo:4:" in result.stderr and reject in result.stderr, result.stderr
            print(result.stderr.split("main.meo:")[-1].strip(), flush=True)
        else:
            assert result.returncode == 0, result.stderr
        return elapsed

    for name in ("ready_signal", "ready_v1"):
        if name == "ready_v1":
            manifest.write_text(config.split("readiness=")[0])
            shutil.copyfile(FIXTURES / "concurrency/tasks/providers/ready_v1.h", manifest.parent / "signal.h")
            shutil.copyfile(FIXTURES / "concurrency/tasks/providers/ready_v1.meo", manifest.parent / "src/signal/api.meo")
        body = (FIXTURES / ("concurrency/tasks/runtime/ready_v1_app.meo" if name == "ready_v1" else "concurrency/tasks/providers/ready_signal.meo")).read_text()
        emit(body)
        samples = [emit(body) for _ in range(5)]
        code = generated.read_bytes()
        print(name, len(code), round(median(samples), 3), flush=True)
        assert b"meoNet" not in code and b"WSAStartup(" not in code
        assert (b"localArm" if name == "ready_v1" else b"signal_create") in code
        run_signal(root, cc, sanitize, name)
        if leaks:
            exe = root / "plain"
            subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", generated, "-lm", "-o", exe], check=True)
            report = subprocess.run(["leaks", "--atExit", "--", exe], capture_output=True,
                                    text=True, timeout=30, check=True)
            assert "0 leaks for 0 total leaked bytes" in report.stdout + report.stderr, report
            print("PASS", name, "leaks", flush=True)
        prefix = "module app;\nimport std.signal as sig;\nvoid main() {\n    "
        call = 'sig.waitFor(42, true, "abc", 5000)'
        init = ("own sig.Signal aOwner = " if name == "ready_signal" else "int64 aValue = ") + call + ";"
        invalid = [
            (init.replace("true", "42"), "expected bool, got int64"),
            ("atomic { " + init + " }", "not allowed in atomic blocks"),
        ]
        if name == "ready_signal":
            invalid.extend([
                (call + ";", "requires a strong Signal local initializer"),
                ("own sig.Signal aOwner = sig.empty(); own sig.Signal bOwner = aOwner;", "requires a direct factory initializer"),
                ("weak sig.Signal aView = sig.empty();", "supported only as a strong local"),
                (init.replace("5000", "false"), "expected int64, got bool"),
            ])
        else:
            invalid.append((init.replace(", 5000", ""), "too few arguments to 'waitFor'"))
        for bad, diagnostic in invalid:
            emit(prefix + bad + "\n}", diagnostic)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cc", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--leaks", action="store_true", help="Check separate macOS binaries with leaks")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        check(Path(folder), args.compiler.resolve(), args.cc.resolve(), args.sanitize, args.leaks)
