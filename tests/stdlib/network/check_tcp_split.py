"""Compare installed TCP implementations and exercise stale IDs after withdrawal."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import shutil
import subprocess
import sys
import tempfile

FIXTURES = TESTS
TARGET = {"win32": "windows", "darwin": "macos", "linux": "linux"}[sys.platform]
BACKENDS = {"windows": "WSAWaitForMultipleEvents", "linux": "epoll_wait", "macos": "kevent("}


LEDGER = """
static unsigned acquired, attempted, released, errors, recycled;
static MeoTcpFd closed_fds[256], generations[256];
static unsigned char live_generation[256];
static int probe_acquire(MeoTcpFd fd) {
    if (acquired >= 256) return 0;
    for (unsigned i = 0; i < acquired; ++i)
        if (live_generation[i] && generations[i] == fd) return 0;
    generations[acquired] = fd;
    live_generation[acquired++] = 1;
    return 1;
}
static int probe_retire(MeoTcpFd fd) {
    unsigned i = 0;
    while (i < acquired && (!live_generation[i] || generations[i] != fd)) ++i;
    if (i == acquired) return 0;
    live_generation[i] = 0;
    ++attempted;
    return 1;
}
"""


def instrument(code):
    # Single isolate. Save scalar identity only. No watch pointer survives withdrawal.
    hooks = {
        "static MeoTcpResult meo_tcp_close_fd(MeoTcpFd fd) {": LEDGER + """
static MeoTcpResult probe_close_fd(MeoTcpFd fd);
static MeoTcpResult meo_tcp_close_fd(MeoTcpFd fd) {
    if (fd == MEO_TCP_INVALID) return probe_close_fd(fd);
    if (!probe_retire(fd)) abort();
    MeoTcpResult result = probe_close_fd(fd);
    if (result.operation) ++errors;
    else closed_fds[released++] = fd;
    return result;
}
static MeoTcpResult probe_close_fd(MeoTcpFd fd) {""",
        "static MeoTcpResult meo_tcp_setup(MeoTcpFd *tcp) {": """
static MeoTcpResult meo_tcp_setup(MeoTcpFd *tcp) {
    if (!probe_acquire(*tcp)) abort();
    for (unsigned i = 0; i < released; ++i) {
        if (*tcp == closed_fds[i]) { ++recycled; break; }
    }""",
        "static void meo_tcp_drain(void) {": """
static uint64_t previous_id;
static uintptr_t previous_fd;
static unsigned arms, withdrawals, reused;
static void meo_tcp_drain(void) {
    if (arms < 192 || arms != withdrawals || reused < 64) abort();
    if (acquired != 256 || attempted != acquired || released + errors != attempted ||
        errors || !meo_tcp_started) abort();
    for (unsigned i = 0; i < acquired; ++i) if (live_generation[i]) abort();""",
        "    meo_tcp_join();": r"""
    meo_tcp_join();
    if (meo_tcp_started) abort();
    fprintf(stderr, "joined sockets=%u recycled=%u watches=%u\n", released, recycled, withdrawals);
""",
        "meo_io_abandon(watch->interest.id);": """
    previous_id = watch->interest.id;
    previous_fd = watch->interest.fd;
    ++withdrawals;
    meo_io_abandon(watch->interest.id);""",
        "int code = p->arm(&watch->interest);": """
    int code = p->arm(&watch->interest);
    if (!code) {
        ++arms;
        if (previous_id) {
            if (previous_fd == watch->interest.fd) ++reused;
            if (previous_id == id ||
                meo_io_complete(&meo_ready_backend, previous_id, 0, 0) != MEO_IO_STALE) abort();
        }
    }""",
    }
    for needle, replacement in hooks.items():
        assert code.count(needle) == 1, needle
        code = code.replace(needle, replacement)
    return code


def check(root, args, compiler, label):
    code = root / "program.c"
    flags = [args.cc.resolve(), "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_TCP_PROBE",
             "-I", root, FIXTURES / "memory/allocations/providers/allocation_probe.c", "-lm"]
    if sys.platform == "win32":
        flags.append("-lws2_32")
    results = []
    for case in ("net_identity", "tcp_async", "tcp_reuse"):
        source = FIXTURES / "language/modules/projects" / case / "main.meo"
        subprocess.run([compiler, "--emit-c", source, code], check=True)
        text = code.read_text()
        if label == "split":
            assert text.count("static const MeoReadyProvider meoNet =") == 1
            for target, marker in BACKENDS.items():
                assert (marker in text) == (target == TARGET), marker
        if case == "tcp_reuse":
            code.write_text(instrument(text))
        exe = root / f"{label}-{case}.exe"
        subprocess.run([*flags, "-o", exe], check=True)
        run = subprocess.run([exe], text=True, capture_output=True, check=True, timeout=60)
        output = run.stdout.strip()
        if case == "tcp_reuse":
            assert output == "64", output
            assert run.stderr.startswith("joined sockets=256 "), run
            print(label, run.stderr.strip(), flush=True)
            if args.leaks:
                report = subprocess.run(["leaks", "--atExit", "--", exe], capture_output=True,
                                        text=True, timeout=60, check=True)
                assert "0 leaks for 0 total leaked bytes" in report.stdout + report.stderr, report
            if args.sanitize:
                clean = root / (label + "-sanitized")
                subprocess.run([args.cc.resolve(), "-std=c99", "-DMEO_RUNTIME_VALIDATE",
                                "-fsanitize=address,undefined", "-fno-omit-frame-pointer",
                                code, "-lm", "-o", clean], check=True)
                assert subprocess.check_output([clean], text=True, timeout=60).strip() == output
        print("PASS", label, case, len(text), repr(output), flush=True)
        results.append(output)
    return results


def missing_input(root, compiler):
    tool = shutil.copy2(compiler, root)
    library = shutil.copytree(compiler.parent / "stdlib", root / "stdlib")
    native = library / "net/native"
    output = root / "saved.c"
    command = [tool, "--emit-c", FIXTURES / "language/modules/projects/net_identity/main.meo", output]
    for target in BACKENDS:
        if target != TARGET:
            shutil.rmtree(native / target)
    subprocess.run(command, check=True)
    saved = output.read_bytes()
    reactor = native / TARGET / "reactor.h"
    original = reactor.read_bytes()
    for bad in (b"", original + b"\0trailing bytes"):
        reactor.write_bytes(bad)
        result = subprocess.run(command, capture_output=True, text=True)
        assert result.returncode == 1 and "invalid native source" in result.stderr, result
        assert output.read_bytes() == saved
    reactor.write_bytes(original)
    subprocess.run(command, check=True)
    assert output.read_bytes() == saved
    reactor.unlink()
    result = subprocess.run(command, capture_output=True, text=True)
    assert result.returncode == 1 and "reactor.h" in result.stderr, result
    assert output.read_bytes() == saved
    print("PASS inactive targets absent and missing active reactor preserves output")


def main():
    parser = argparse.ArgumentParser()
    for name in ("compiler", "reference", "cc"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--leaks", action="store_true")
    parser.add_argument("--allow-stress", action="store_true")
    args = parser.parse_args()
    if not args.allow_stress:
        parser.error("This legacy comparison includes 64 live TCP rounds. Stress is opt-in.")
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        old = check(root, args, args.reference.resolve(), "reference")
        new = check(root, args, args.compiler.resolve(), "split")
        assert old == new
        missing_input(root, args.compiler.resolve())


if __name__ == "__main__":
    main()
