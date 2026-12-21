#!/usr/bin/env python3
"""Test the experimental Linux source-file CLI with Clang."""

import argparse
import errno
import json
import os
import platform
from pathlib import Path
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]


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

    with tempfile.TemporaryDirectory(prefix="vo4-linux-cli-") as directory:
        root = Path(directory)
        compiler = root / "vo4c"
        subprocess.run([sys.executable, str(ROOT / "scripts" / "build.py"),
                        "--clang", str(clang), "--output", str(compiler)], check=True)
        env = os.environ.copy()
        env["VO4_CLANG"] = str(clang)

        probe = root / "source-build-probe"
        subprocess.run([str(cc), "-std=c99", "-I", str(ROOT / "compiler" / "include"),
                        "-I", str(ROOT / "compiler" / "src" / "driver"), "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(probe),
                        str(ROOT / "tests" / "fixtures" / "source_build_probe.c"),
                        str(ROOT / "compiler" / "src" / "driver" / "common" / "source_build.c")],
                       check=True, cwd=root)
        subprocess.run([str(probe)], check=True, cwd=root)

        temp_probe = root / "source-temp-probe"
        subprocess.run([str(cc), "-std=c99", "-I", str(ROOT / "compiler" / "src" / "driver"),
                        "-o", str(temp_probe),
                        str(ROOT / "tests" / "fixtures" / "linux_source_temp_probe.c")],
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
                fallback_env.pop("VO4_CLANG", None)
            else:
                fallback_env["VO4_CLANG"] = value
            run([compiler, source], environment=fallback_env)
            if run([executable]).stdout != "42\n":
                raise RuntimeError("Backend PATH fallback produced incorrect output")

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
        broken_env["VO4_CLANG"] = str(root / "missing-clang")
        run([compiler, source], status=1, contains="could not start Clang", environment=broken_env)
        if executable.read_bytes() != original_binary or not generated.is_file():
            raise RuntimeError("Backend failure did not preserve outputs")
        empty_backend = root / "empty-backend"
        empty_backend.write_text("#!/bin/sh\nexit 0\n", encoding="utf-8")
        empty_backend.chmod(0o755)
        broken_env["VO4_CLANG"] = str(empty_backend)
        run([compiler, source], status=1, contains="did not produce an executable", environment=broken_env)
        if executable.read_bytes() != original_binary:
            raise RuntimeError("Empty backend output replaced the executable")
        if list(app.glob("*.vo4-*")):
            raise RuntimeError("Temporary output was not removed")

        process_cases = json.loads((ROOT / "tests" / "fixtures" / "process_arguments_cases.json")
                                   .read_text(encoding="utf-8"))
        source.write_text(process_cases["programs"]["arguments"], encoding="utf-8")
        run([compiler, source])
        prefix = "count:0\ntrue\ntrue\ntrue\n"
        if run([executable]).stdout != prefix:
            raise RuntimeError("Empty process arguments were incorrect")
        if run([executable, "alpha", "", "two words", "café"]).stdout != (
                "count:4\ntrue\ntrue\ntrue\narg:alpha\narg:\narg:two words\narg:café\n"):
            raise RuntimeError("Process arguments were incorrect")
        invalid = subprocess.run([os.fsencode(executable), b"first", b"\xff"], cwd=root, env=env,
                                 capture_output=True, timeout=30)
        if invalid.returncode != 0 or invalid.stdout != (
                f"count:2\ntrue\ntrue\ntrue\narg:first\nerror:encoding:{errno.EILSEQ}\n".encode()):
            raise RuntimeError(f"Invalid argument encoding was not reported: {invalid.stdout!r} {invalid.stderr!r}")
        source.write_text(process_cases["programs"]["allocation"], encoding="utf-8")
        run([compiler, "--emit-c", source, root / "program.c"])
        probe = root / "process-allocation"
        run([cc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-DPROCESS_ARGUMENT_PROBE",
             "-I", root, "-o", probe, ROOT / "tests" / "fixtures" / "allocation_probe.c"])
        for failure in range(1, 33):
            result = subprocess.run([str(probe), str(failure), "payload"], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=30)
            if result.returncode == 0 and result.stdout == "true\n" and not result.stderr:
                if failure == 1:
                    raise RuntimeError("Process argument allocation sweep exercised no failures")
                break
            if (result.returncode != 1 or "VO4 string allocation failed" not in result.stderr or
                    "live allocation at exit" in result.stderr or "allocation accounting mismatch" in result.stderr):
                raise RuntimeError(f"Process argument allocation failure {failure} leaked: {result.stderr}")
        else:
            raise RuntimeError("Process argument allocation sweep exceeded its limit")
        source.write_text("module app; import builtin.process as p; void main() { "
                          "p.setExitCode(41); try { p.setExitCode(-1); } "
                          "catch (p.ProcessError v_error) { print(v_error.v_operation); } "
                          "p.setExitCode(300); }", encoding="utf-8")
        run([compiler, source])
        if run([executable], status=44).stdout != "exitCode\n":
            raise RuntimeError("Process exit code or invalid-code handling was incorrect")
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
        run([compiler, "build"], status=1, contains="cannot read manifest")
        run([compiler, "--native-lib", "missing"], status=2, contains="usage:")
        run([compiler], status=2, contains="usage:")
        print("PASS Linux CLI source builds, module loading, output safety, and unsupported features")


if __name__ == "__main__":
    main()
