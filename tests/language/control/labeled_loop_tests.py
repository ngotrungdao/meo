"""Exercise labeled jumps through the project pipeline and allocation probe."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import os
import re
import subprocess
import tempfile

FIX = TESTS
EXPECTED = ["1212", "first", "second", "3", "4", "5"]


def run(cwd, *args, success=True):
    result = subprocess.run(args, cwd=cwd, capture_output=True, text=True, encoding="utf8",
                            timeout=60)
    assert (result.returncode == 0) == success, (args, result.returncode, result.stdout, result.stderr)
    return result


def project_tests(root, compiler):
    run(root, compiler, "create", "cli", "labeled_loops")
    project = root / "labeled_loops"
    source = project / "src/labeled_loops/main.meo"
    original = (FIX / "language/control/runtime/labeled_loops.meo").read_bytes()
    source.write_bytes(original)
    output = run(project, compiler, "run")
    assert output.stdout.splitlines() == EXPECTED, output
    binary = project / "build" / ("labeled_loops.exe" if os.name == "nt" else "labeled_loops")
    previous = binary.read_bytes()
    cases = [
        ("missing: if (true) {}", "must name"),
        ("bad: switch (1) { default: break; }", "must name"),
        ("a: while (true) { a: while (false) {} }", "duplicate active"),
        ("while (false) { continue missing; }", "no enclosing"),
        ("a: while (false) {} break a;", "no enclosing"),
        ("break later; later: while (false) {}", "no enclosing"),
        ("a: while (true) { try {} finally { continue a; } }", "no enclosing"),
        ("a: while (true) { own Task<void> task = async { continue a; }; }", "no enclosing"),
        ("a: while (true) { own Reader fnOwner = () { break a; return 0; }; }", "no enclosing"),
    ]
    for statement, message in cases:
        source.write_text("module labeled_loops;\nalias Reader = int64 Function();\n"
                          "void main() {\n    " + statement + "\n}\n", encoding="utf8")
        for command in ("check", "build"):
            error = run(project, compiler, command, success=False)
            diagnostic = error.stdout + error.stderr
            assert message in diagnostic and "main.meo:4" in diagnostic, (statement, diagnostic)
        assert binary.read_bytes() == previous
    source.write_bytes(original)
    assert run(project, compiler, "run").stdout.splitlines() == EXPECTED
    print("PASS labeled loop project and diagnostics", flush=True)


def allocation_tests(root, compiler, cc):
    src = root / "main.meo"
    src.write_text((FIX / "language/control/runtime/labeled_loops.meo").read_text(encoding="utf8").split("\n", 1)[1],
                   encoding="utf8")
    run(root, compiler, "--emit-c", src, root / "program.c")
    exe = root / "probe.exe"
    flags = []
    if os.name == "nt":
        dist = cc.parents[2]
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={dist / 'mingw'}", f"--ld-path={dist / 'llvm/bin/ld.lld.exe'}",
                 "-rtlib=libgcc", "-static"]
    run(root, cc, *flags, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
        "-DMEO_REPORT_LIVE_BYTES", "-I", root, FIX / "memory/allocations/providers/allocation_probe.c", "-lm", "-o", exe)
    normal = run(root, exe, "count")
    assert normal.stdout.splitlines() == EXPECTED and "final 0\n" in normal.stderr, normal
    count = int(re.search(r"allocation attempts (\d+)", normal.stderr)[1])
    assert count > 0
    for at in range(1, count + 1):
        failure = run(root, exe, str(at), success=False)
        assert "final 0\n" in failure.stderr and failure.returncode == 1, failure
        assert "MEO " in failure.stderr and "Wrong" not in failure.stderr, failure
    print(f"PASS labeled loop cleanup, {count} runtime allocation failures, zero live bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cc", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-loops-") as tmp:
        project_tests(Path(tmp), args.compiler.resolve())
        allocation_tests(Path(tmp), args.compiler.resolve(), args.cc.resolve())
