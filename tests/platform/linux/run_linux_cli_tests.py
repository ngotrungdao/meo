#!/usr/bin/env python3
"""Test the experimental Linux source-file CLI with Clang."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import platform
import subprocess
import sys
import tempfile

from tests.platform.linux.posix_process_arguments import check_process_arguments


ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    args = parser.parse_args()
    if not sys.platform.startswith("linux"):
        parser.error("Linux is required")
    clang, cc = args.clang.resolve(), args.cc.resolve()
    if not clang.is_file() or not os.access(clang, os.X_OK):
        parser.error("Clang must be an executable file")
    if not cc.is_file() or not os.access(cc, os.X_OK):
        parser.error("The auxiliary C compiler must be an executable file")

    with tempfile.TemporaryDirectory(prefix="meo-linux-cli-") as directory:
        root = Path(directory)
        compiler = root / "meo"
        subprocess.run([sys.executable, str(ROOT / "scripts" / "build.py"),
                        "--clang", str(clang), "--output", str(compiler)], check=True)
        env = os.environ.copy()
        env["MEO_CLANG"] = str(clang)

        probe = root / "source-build-probe"
        subprocess.run([str(cc), "-std=c99", "-I", str(ROOT / "compiler" / "include"),
                        "-I", str(ROOT / "driver"), "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(probe),
                        str(ROOT / "tests" / "compiler/analysis/providers/source_build_probe.c"),
                        str(ROOT / "driver" / "common" / "source_build.c")],
                       check=True, cwd=root)
        subprocess.run([str(probe)], check=True, cwd=root)

        temp_probe = root / "source-temp-probe"
        subprocess.run([str(cc), "-std=c99", "-I", str(ROOT / "driver"),
                        "-o", str(temp_probe),
                        str(ROOT / "tests" / "platform/linux/providers/linux_source_temp_probe.c")],
                       check=True, cwd=root)
        subprocess.run([str(temp_probe)], check=True, cwd=root, capture_output=True)

        def run(command, status=0, contains=None, environment=env):
            result = subprocess.run([str(value) for value in command], cwd=root, env=environment,
                                    capture_output=True, text=True)
            if result.returncode != status or (contains is not None and contains not in result.stderr):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        build = [sys.executable, ROOT / "scripts" / "build.py", "--clang", clang]
        run([*build, "--output", clang], status=1, contains="cannot replace Clang")
        run([*build, "--output", ROOT / "dist" / "meo-linux"], status=1,
            contains="outside the Windows dist directory")

        app = root / "project with spaces" / "app"
        helper = app.parent / "helper"
        app.mkdir(parents=True)
        helper.mkdir()
        source = app / "main.meo"
        source.write_text("module app; import std.console { print }; import helper; void main() { print(helper.value()); }", encoding="utf-8")
        (helper / "a.meo").write_text("module helper; public int64 value() { return number(); }", encoding="utf-8")
        (helper / "b.meo").write_text("module helper; int64 number() { return 42; }", encoding="utf-8")
        run([compiler, source])
        executable = source.with_suffix("")
        if run([executable]).stdout != "42\n":
            raise RuntimeError("Module program produced incorrect output")
        architecture = platform.machine().lower()
        native_target = {"x86_64": "linux-x86_64", "aarch64": "linux-arm64"}.get(architecture)
        if not native_target:
            raise RuntimeError(f"Unsupported test host architecture: {architecture}")
        run([compiler, "--target", native_target, source])
        if run([executable]).stdout != "42\n":
            raise RuntimeError("Explicit native target produced incorrect output")
        for arguments in (["--target"], ["--target", "bogus"],
                          ["--target", native_target, "--target", native_target]):
            run([compiler, *arguments, source], status=2)
            run([compiler, "build", *arguments], status=2)
        generated = source.with_suffix(".c")
        if not generated.is_file():
            raise RuntimeError("Generated C file is missing")

        backend_dir = root / "backend path"
        backend_dir.mkdir()
        (backend_dir / "clang").symlink_to(clang)
        fallback_env = dict(env, PATH=str(backend_dir) + os.pathsep + env.get("PATH", ""))
        for value in (None, ""):
            if value is None:
                fallback_env.pop("MEO_CLANG", None)
            else:
                fallback_env["MEO_CLANG"] = value
            run([compiler, source], environment=fallback_env)
            if run([executable]).stdout != "42\n":
                raise RuntimeError("Backend PATH fallback produced incorrect output")

        output = root / "output file.c"
        run([compiler, "--emit-c", source, output])
        if not output.is_file():
            raise RuntimeError("Explicit C output is missing")
        extra = app / "extra.meo"
        extra.write_text("module app; int64 another() { return 7; }", encoding="utf-8")
        run([compiler, "--emit-c", source, extra, output])
        extra.unlink()
        original_c = output.read_bytes()
        original_binary = executable.read_bytes()
        alias = root / "source alias.c"
        alias.symlink_to(source)
        original_source = source.read_bytes()
        run([compiler, "--emit-c", source, alias])
        if source.read_bytes() != original_source or alias.is_symlink():
            raise RuntimeError("C output replaced its source through a symlink")

        (helper / "b.meo").unlink()
        run([compiler, "--emit-c", source, output], status=1)
        if output.read_bytes() != original_c:
            raise RuntimeError("Compilation failure overwrote existing C output")
        (helper / "b.meo").write_text("module helper; int64 number() { return 42; }", encoding="utf-8")
        broken_env = env.copy()
        broken_env["MEO_CLANG"] = str(root / "missing-clang")
        run([compiler, source], status=1, contains="could not start Clang", environment=broken_env)
        if executable.read_bytes() != original_binary or not generated.is_file():
            raise RuntimeError("Backend failure did not preserve outputs")
        empty_backend = root / "empty-backend"
        empty_backend.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        empty_backend.chmod(0o755)
        broken_env["MEO_CLANG"] = str(empty_backend)
        run([compiler, source], status=1, contains="did not produce an executable", environment=broken_env)
        if executable.read_bytes() != original_binary:
            raise RuntimeError("Empty backend output replaced the executable")
        if list(app.glob("*.meo-*")):
            raise RuntimeError("Temporary output was not removed")

        check_process_arguments(compiler, cc, env)
        source.write_text('extern "C" int64 external_function(); void main() {}', encoding="utf-8")
        run([compiler, source], status=1, contains="native interoperability is not supported")
        source.write_text("class Item {} void main() { own Set<weak Item> items = new Set<weak Item>(); }",
                          encoding="utf-8")
        run([compiler, "--emit-c", "--no-weak-sets", source], status=1,
            contains="weak sets are disabled by compiler option")
        source.write_text("class Item {} void main() { own Map<weak Item, int64> items = new Map<weak Item, int64>(); }",
                          encoding="utf-8")
        run([compiler, "--emit-c", "--no-weak-map-keys", source], status=1,
            contains="weak map keys are disabled by compiler option")
        run([compiler, "build"], status=1, contains="cannot read manifest")
        run([compiler, "--native-lib", "missing"], status=2, contains="usage:")
        run([compiler], status=2, contains="usage:")
        subprocess.run([sys.executable, str(ROOT / "tests" / "language/classes/class_copy.py"),
                        "--compiler", str(compiler), "--save", str(root / "class-copy")], check=True)
        print("PASS Linux CLI source builds, module loading, output safety, and unsupported features")


if __name__ == "__main__":
    main()
