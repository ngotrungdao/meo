#!/usr/bin/env python3
"""Test the experimental Linux source-file CLI with a separate TinyCC."""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    if not sys.platform.startswith("linux"):
        parser.error("Linux is required")
    tcc = args.tcc.resolve()
    if not tcc.is_file() or not os.access(tcc, os.X_OK):
        parser.error("TinyCC must be an executable file")

    with tempfile.TemporaryDirectory(prefix="vo4-linux-cli-") as directory:
        root = Path(directory)
        compiler = root / "vo4c"
        subprocess.run([sys.executable, str(ROOT / "scripts" / "build.py"),
                        "--tcc", str(tcc), "--output", str(compiler)], check=True)
        env = os.environ.copy()
        env["VO4_TCC"] = str(tcc)

        def run(command, status=0, contains=None, environment=env):
            result = subprocess.run([str(value) for value in command], cwd=root, env=environment,
                                    capture_output=True, text=True)
            if result.returncode != status or (contains is not None and contains not in result.stderr):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        build = [sys.executable, ROOT / "scripts" / "build.py", "--tcc", tcc]
        run([*build, "--output", tcc], status=1, contains="cannot replace TinyCC")
        run([*build, "--output", ROOT / "dist" / "vo4c-linux"], status=1,
            contains="outside the Windows dist and tiny directories")

        app = root / "project with spaces" / "app"
        helper = app.parent / "helper"
        app.mkdir(parents=True)
        helper.mkdir()
        source = app / "main.vo4"
        source.write_text("module app; import helper; void main() { print(helper.value()); }", encoding="utf-8")
        (helper / "a.vo4").write_text("module helper; public int64 value() { return number(); }", encoding="utf-8")
        (helper / "b.vo4").write_text("module helper; int64 number() { return 42; }", encoding="utf-8")
        run([compiler, source])
        executable = source.with_suffix("")
        if run([executable]).stdout != "42\n":
            raise RuntimeError("Module program produced incorrect output")
        generated = source.with_suffix(".c")
        if not generated.is_file():
            raise RuntimeError("Generated C file is missing")

        output = root / "output file.c"
        run([compiler, "--emit-c", source, output])
        if not output.is_file():
            raise RuntimeError("Explicit C output is missing")
        extra = app / "extra.vo4"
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

        (helper / "b.vo4").unlink()
        run([compiler, "--emit-c", source, output], status=1)
        if output.read_bytes() != original_c:
            raise RuntimeError("Compilation failure overwrote existing C output")
        (helper / "b.vo4").write_text("module helper; int64 number() { return 42; }", encoding="utf-8")
        broken_env = env.copy()
        broken_env["VO4_TCC"] = str(root / "missing-tcc")
        run([compiler, source], status=1, contains="could not start TinyCC", environment=broken_env)
        if executable.read_bytes() != original_binary or not generated.is_file():
            raise RuntimeError("Backend failure did not preserve outputs")
        empty_backend = root / "empty-backend"
        empty_backend.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        empty_backend.chmod(0o755)
        broken_env["VO4_TCC"] = str(empty_backend)
        run([compiler, source], status=1, contains="did not produce an executable", environment=broken_env)
        if executable.read_bytes() != original_binary:
            raise RuntimeError("Empty backend output replaced the executable")
        if list(app.glob("*.vo4-*")):
            raise RuntimeError("Temporary output was not removed")

        source.write_text("module app; import builtin.process; void main() {}", encoding="utf-8")
        run([compiler, source], status=1, contains="builtin.process is not supported")
        for name, arguments in (
            ("saveText", '"x", "text"'), ("createDirectory", '"x"'),
            ("listDirectory", '"x", s_names, 1, 1'), ("removeFile", '"x"'),
            ("removeDirectory", '"x"'), ("rename", '"x", "y"'),
        ):
            source.write_text("module app; import builtin.filesystem as fs; void main() { "
                              f"List<string> s_names = new List<string>(); fs.{name}({arguments}); }}",
                              encoding="utf-8")
            run([compiler, source], status=1, contains=f"filesystem.{name} is not supported on Linux")
        source.write_text("module app; import builtin.filesystem { createDirectory }; "
                          "alias Action = void Function(string); "
                          "void main() { Action v_action = createDirectory; }", encoding="utf-8")
        run([compiler, source], status=1, contains="filesystem functions are not supported as callables")
        source.write_text('extern "C" int64 external_function(); void main() {}', encoding="utf-8")
        run([compiler, source], status=1, contains="native interoperability is not supported")
        source.write_text("class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }",
                          encoding="utf-8")
        run([compiler, "--emit-c", "--no-weak-sets", source], status=1,
            contains="weak sets are disabled by compiler option")
        source.write_text("class Item {} void main() { Map<weak Item, int64> s_items = new Map<weak Item, int64>(); }",
                          encoding="utf-8")
        run([compiler, "--emit-c", "--no-weak-map-keys", source], status=1,
            contains="weak map keys are disabled by compiler option")
        run([compiler, "build"], status=1, contains="package builds")
        run([compiler, "--native-lib", "missing"], status=1, contains="native interoperability")
        run([compiler], status=2, contains="usage:")
        print("PASS Linux CLI source builds, module loading, output safety, and unsupported features")


if __name__ == "__main__":
    main()
