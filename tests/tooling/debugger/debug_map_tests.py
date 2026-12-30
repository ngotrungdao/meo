#!/usr/bin/env python3
"""Build and run the compiler debug-map contract probe."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import subprocess
import tempfile


ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--cc-arg", action="append", default=[])
    args = parser.parse_args()
    cc = args.cc.resolve()
    extra = list(args.cc_arg)
    if os.name == "nt" and len(cc.parents) >= 3:
        dist = cc.parents[2]
        clang = dist / "llvm" / "bin" / "clang.exe"
        if cc == clang.resolve() and (dist / "mingw").is_dir():
            extra = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={dist / 'mingw'}",
                     f"--ld-path={dist / 'llvm' / 'bin' / 'ld.lld.exe'}",
                     "-rtlib=libgcc", "-static"] + extra
    with tempfile.TemporaryDirectory(prefix="meo-debug-map-") as directory:
        root = Path(directory)
        executable = root / ("debug-map-probe.exe" if os.name == "nt" else "debug-map-probe")
        command = [str(cc), *extra, "-std=c99", "-Wall", "-I", str(ROOT / "compiler" / "include"),
                   "-o", str(executable), str(ROOT / "tests" / "tooling/debugger/providers/debug_map_probe.c"),
                   str(ROOT / "compiler" / "src" / "debug" / "debug_map.c"),
                   str(ROOT / "compiler" / "src" / "debug" / "debug_map_writer.c"),
                   str(ROOT / "compiler" / "src" / "debug" / "debug_map_reader.c")]
        compiled = subprocess.run(command, cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if compiled.returncode:
            raise RuntimeError("debug map probe build failed:\n" +
                               compiled.stderr.decode("utf-8", "replace"))
        result = subprocess.run([str(executable)], cwd=root, stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE)
        if result.returncode or "PASS debug-map contract" not in \
                result.stdout.decode("utf-8", "replace"):
            raise RuntimeError("debug map probe failed:\n" +
                               result.stdout.decode("utf-8", "replace") +
                               result.stderr.decode("utf-8", "replace"))
        print("PASS debug-map contract", flush=True)
        command[command.index(str(ROOT / "tests/tooling/debugger/providers/debug_map_probe.c"))] = str(
            ROOT / "tests/tooling/debugger/providers/debug_handlers_probe.c")
        command.extend(["-include", str(ROOT / "tests/tooling/debugger/providers/debug_allocations.h")])
        # The graph probe includes debug_view.c to test private invariants.
        command.append(str(ROOT / "tests/tooling/debugger/providers/debug_task_graph_probe.c"))
        command.extend(str(ROOT / "driver" / name) for name in
                       ("debug/debug_evaluate.c", "common/json.c"))
        subprocess.run(command, cwd=root, check=True)
        clean_env = dict(os.environ, MEO_DEBUG_TASKS="0", MEO_DEBUG_OWNERSHIP="0", MEO_DEBUG_RAW_C="0")
        subprocess.run([executable], cwd=root, check=True, env=clean_env)


if __name__ == "__main__":
    main()
