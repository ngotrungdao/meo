#!/usr/bin/env python3
"""Exercise the experimental macOS source-file compiler."""

import argparse
import os
from pathlib import Path
import platform
import struct
import subprocess
import sys
import tempfile

from posix_process_arguments import check_process_arguments


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    args = parser.parse_args()
    compiler, clang, cc = args.compiler.resolve(), args.clang.resolve(), args.cc.resolve()
    env = dict(os.environ, MEO_CLANG=str(clang))

    with tempfile.TemporaryDirectory(prefix="meo-macos-cli-", dir="/tmp") as directory:
        root = Path(directory)
        project = root / "project café;$(touch injected)"
        app, helper = project / "app", project / "helper"
        app.mkdir(parents=True)
        helper.mkdir()
        source, generated, executable = app / "main.meo", app / "main.c", app / "main"
        source.write_text("module app; import std.console { print }; import helper; void main() { print(helper.value()); }", encoding="utf-8")
        (helper / "main.meo").write_text("module helper; public int64 value() { return 42; }", encoding="utf-8")

        def run(*command, status=0, contains=None, environment=env):
            result = subprocess.run([str(value) for value in command], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=120)
            if result.returncode != status or (contains and contains not in result.stderr):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        run(compiler, source)
        if run(executable).stdout != "42\n" or not generated.is_file():
            raise RuntimeError("macOS module executable produced incorrect output")
        pinned = "--require-pinned-native-libraries"
        run(compiler, pinned, source)
        if run(executable).stdout != "42\n":
            raise RuntimeError("Pinned-library mode changed a build without native libraries")
        run(compiler, pinned, "--emit-c", source, root / "unused.c", status=2,
            contains="runtime identity pinning cannot be combined")
        run(compiler, pinned, "--target", "ios-arm64-simulator", source, status=2,
            contains="runtime identity pinning cannot be combined")
        run(compiler, pinned, "--allow-unsafe-macos-native-snapshots", source,
            contains="unsafe native snapshots have been removed")
        if (root / "injected").exists():
            raise RuntimeError("backend interpreted the source path as a shell command")
        copied_compiler = project / "meoc"
        run(sys.executable, ROOT / "scripts" / "build.py", "--clang", clang, "--output", copied_compiler)
        run(copied_compiler, "--emit-c", source, root / "copied.c")
        run(sys.executable, ROOT / "scripts" / "build.py", "--clang", clang, "--output", clang,
            status=1, contains="cannot replace Clang")
        if (root / "injected").exists():
            raise RuntimeError("compiler build interpreted the output path as a shell command")
        binary = executable.read_bytes()
        output = root / "output file.c"
        run(compiler, "--emit-c", source, output)
        original_c = output.read_bytes()
        (helper / "main.meo").unlink()
        run(compiler, "--emit-c", source, output, status=1)
        if output.read_bytes() != original_c:
            raise RuntimeError("compilation failure replaced existing C output")
        (helper / "main.meo").write_text("module helper; public int64 value() { return 42; }", encoding="utf-8")
        run(compiler, source, status=1, contains="could not start Clang",
            environment=dict(env, MEO_CLANG=str(root / "missing-clang")))
        if executable.read_bytes() != binary:
            raise RuntimeError("backend failure replaced existing executable")
        fake = root / "fake-backend"
        fake.write_text("#!/bin/sh\nprintf '\\177ELF' > \"$3\"\n", encoding="utf-8")
        fake.chmod(0o755)
        run(compiler, source, status=1, contains="did not produce a native macOS executable",
            environment=dict(env, MEO_CLANG=str(fake)))
        if executable.read_bytes() != binary:
            raise RuntimeError("invalid backend output replaced existing executable")
        cpu = {"arm64": 0x0100000C, "x86_64": 0x01000007}[platform.machine().lower()]
        truncated = struct.pack("<IIII", 0xFEEDFACF, cpu, 0, 2)
        fake.write_text("#!/bin/sh\nprintf '" +
                        "".join(f"\\{byte:03o}" for byte in truncated) + "' > \"$3\"\n",
                        encoding="utf-8")
        run(compiler, source, status=1, contains="did not produce a native macOS executable",
            environment=dict(env, MEO_CLANG=str(fake)))
        if executable.read_bytes() != binary:
            raise RuntimeError("truncated backend output replaced existing executable")
        source.write_text('extern "C" int64 external_function(); void main() {}', encoding="utf-8")
        run(compiler, source, status=1, contains="require at least one --c-header")
        if executable.read_bytes() != binary:
            raise RuntimeError("rejected native declaration replaced existing executable")
        run(compiler, "--native-lib", "missing", source, status=1, contains="require at least one --c-header")
        if list(app.glob("*.meo-*")):
            raise RuntimeError("temporary compiler output was not removed")
        check_process_arguments(compiler, cc, env)
        subprocess.run([sys.executable, str(ROOT / "tests" / "harness" / "class_copy.py"),
                        "--compiler", str(compiler), "--save", str(root / "class-copy")], check=True)
        runtime_c = root / "program.c"
        run(compiler, "--emit-c", ROOT / "tests" / "fixtures" / "struct_class_field.meo", runtime_c)
        probe = root / "runtime-probe"
        run(cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", probe,
            ROOT / "tests" / "fixtures" / "allocation_probe.c", "-lm")
        for failure in range(1, 65):
            result = subprocess.run([str(probe), str(failure)], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout == "6\n7\ntrue\n" and not result.stderr:
                if failure == 1:
                    raise RuntimeError("runtime allocation sweep exercised no failures")
                break
            errors = ("MEO object allocation failed", "MEO embedded object allocation failed",
                      "MEO weak handle acquisition failed", "MEO string allocation failed",
                      "MEO exception storage failed")
            if (result.returncode != 1 or not any(error in result.stderr for error in errors) or
                "live allocation at exit" in result.stderr or "allocation accounting mismatch" in result.stderr):
                raise RuntimeError(f"runtime allocation failure {failure} leaked: {result.stderr}")
        else:
            raise RuntimeError("runtime allocation sweep exceeded its limit")
        print(f"PASS runtime cleanup after {failure - 1} allocation failures")
        print("PASS macOS source builds, module loading, output safety, and native header requirements")


if __name__ == "__main__":
    main()
