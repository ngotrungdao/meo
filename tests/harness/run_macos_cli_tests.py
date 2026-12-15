#!/usr/bin/env python3
"""Exercise the experimental macOS source-file compiler."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    env = dict(os.environ, VO4_TCC=str(tcc))

    with tempfile.TemporaryDirectory(prefix="vo4-macos-cli-") as directory:
        root = Path(directory)
        project = root / "project café;$(touch injected)"
        app, helper = project / "app", project / "helper"
        app.mkdir(parents=True)
        helper.mkdir()
        source, generated, executable = app / "main.vo4", app / "main.c", app / "main"
        source.write_text("module app; import helper; void main() { print(helper.value()); }", encoding="utf-8")
        (helper / "main.vo4").write_text("module helper; public int64 value() { return 42; }", encoding="utf-8")

        def run(*command, status=0, contains=None, environment=env):
            result = subprocess.run([str(value) for value in command], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=120)
            if result.returncode != status or (contains and contains not in result.stderr):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        run(compiler, source)
        if run(executable).stdout != "42\n" or not generated.is_file():
            raise RuntimeError("macOS module executable produced incorrect output")
        if (root / "injected").exists():
            raise RuntimeError("backend interpreted the source path as a shell command")
        binary = executable.read_bytes()
        output = root / "output file.c"
        run(compiler, "--emit-c", source, output)
        original_c = output.read_bytes()
        (helper / "main.vo4").unlink()
        run(compiler, "--emit-c", source, output, status=1)
        if output.read_bytes() != original_c:
            raise RuntimeError("compilation failure replaced existing C output")
        (helper / "main.vo4").write_text("module helper; public int64 value() { return 42; }", encoding="utf-8")
        run(compiler, source, status=1, contains="could not start TinyCC",
            environment=dict(env, VO4_TCC=str(root / "missing-tcc")))
        if executable.read_bytes() != binary:
            raise RuntimeError("backend failure replaced existing executable")
        fake = root / "fake-backend"
        fake.write_text("#!/bin/sh\nprintf '\\177ELF' > \"$3\"\n", encoding="utf-8")
        fake.chmod(0o755)
        run(compiler, source, status=1, contains="did not produce a native macOS executable",
            environment=dict(env, VO4_TCC=str(fake)))
        if executable.read_bytes() != binary:
            raise RuntimeError("invalid backend output replaced existing executable")
        source.write_text('extern "C" int64 external_function(); void main() {}', encoding="utf-8")
        run(compiler, source, status=1, contains="native interoperability is not yet supported")
        if executable.read_bytes() != binary:
            raise RuntimeError("rejected native declaration replaced existing executable")
        run(compiler, "--native-lib", "missing", source, status=2, contains="usage:")
        if list(app.glob("*.vo4-*")):
            raise RuntimeError("temporary compiler output was not removed")
        print("PASS macOS source builds, module loading, output safety, and unsupported native declarations")


if __name__ == "__main__":
    main()
