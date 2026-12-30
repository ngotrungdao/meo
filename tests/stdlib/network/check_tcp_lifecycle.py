"""Compile a single offline probe. No installed package, sockets or real workers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import subprocess
import tempfile

from tests.stdlib.network.check_tcp_split import LEDGER

ROOT = TESTS.parent
NET = ROOT / "stdlib/net/native"


def runtime(name):
    lines = (ROOT / f"runtime/{name}_runtime.h").read_text().splitlines()
    return "".join(json.loads(line.strip().rstrip(";")) for line in lines
                   if line.strip().startswith('"'))


def function(source, signature):
    start = source.index(signature)
    return source[start:source.index("\n}", start) + 2] + "\n"


def generate():
    ready = runtime("readiness")
    ops = runtime("async_operation")
    pieces = {
        "ledger": LEDGER,
        "api": ready[:ready.index("typedef struct MeoReadyCleanup")],
        "setup": function((NET / "address.h").read_text(), "static MeoTcpResult meo_tcp_setup"),
        "finish": function((NET / "connect.h").read_text(), "static MeoTcpResult meo_tcp_finish"),
        "operations": ops[ops.index("static int meo_io_drained,"):
                          ops.index("static MeoWorker *meo_choose_worker_locked")] +
                      "".join(function(ops, sig) for sig in (
                          "static MeoIoOperation **meo_io_find_locked(",
                          "static void meo_io_report_locked(void) {",
                          "static void meo_io_monitor_locked(void) {",
                          "static MeoIoNotice meo_io_publish(",
                          "static MeoIoNotice meo_io_complete(",
                          "static void meo_io_cancel_wait_locked(",
                          "static int meo_io_deliverable_locked(",
                          "static void meo_io_collect(void) {")),
        "owner": function(ready, "static int meo_ready_monitor(") +
                 ready[ready.index("static MeoReadyResult meo_ready_error("):
                       ready.index("static void meo_ready_release(")] +
                 function(ready, "static void meo_ready_unwatch("),
        "watch": function(ready, "static int meo_ready_watch("),
        "transfer": function(ops, "static int meo_io_range(") +
                    function(ops, "static unsigned char *meo_io_resolve(") +
                    function(ready, "static MeoReadyResult meo_ready_transfer("),
    }
    code = (ROOT / "tests/stdlib/network/providers/tcp_lifecycle_probe.c").read_text()
    for name, body in pieces.items():
        marker = f"/* @{name} */"
        if code.count(marker) != 1:
            raise ValueError(name)
        code = code.replace(marker, body)
    return code


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cc", default="clang")
    parser.add_argument("--llvm-root", type=Path)
    args = parser.parse_args()
    command = [args.cc]
    if args.llvm_root:
        root = args.llvm_root.resolve()
        command = [root / "llvm/bin/clang.exe", "--no-default-config",
                   "--target=x86_64-w64-windows-gnu", f"--sysroot={root / 'mingw'}",
                   f"--ld-path={root / 'llvm/bin/ld.lld.exe'}", "-rtlib=libgcc", "-static"]
    with tempfile.TemporaryDirectory() as folder:
        source = Path(folder) / "probe.c"
        exe = source.with_suffix(".exe")
        source.write_text(generate())
        subprocess.run([*command, "-std=c99", "-Werror=implicit-function-declaration",
                        "-I", NET, source, "-o", exe], timeout=15, check=True)
        result = subprocess.run([exe], timeout=3, capture_output=True, text=True)
        expected = ("MEO 0 ms provider drain provider #1 cancelled 2 disposed 0 requests 0 bytes 0\n"
                    "MEO still waiting for asynchronous backend shutdown\n"
                    "MEO shutdown provider drain backend #0 provider #1 age 20 ms pending 0 bytes 0\n"
                    "MEO TCP reactor wake\nMEO TCP reactor join\nMEO TCP reactor disposed\n")
        if result.returncode or result.stderr != expected or result.stdout != "PASS\n":
            raise RuntimeError(result)
        print("PASS offline TCP lifecycle, cancellation, buffer retry and delayed shutdown")


if __name__ == "__main__":
    main()
