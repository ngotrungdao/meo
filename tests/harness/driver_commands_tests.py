#!/usr/bin/env python3
"""Verify the create/run developer commands without a shell or hidden build path."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    root = Path(tempfile.mkdtemp(prefix="vo4-driver-commands-"))
    try:
        def run(arguments, cwd=root, expect=None):
            result = subprocess.run([str(compiler), *map(str, arguments)], cwd=cwd,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            status = result.returncode
            if os.name == "nt" and status >= 0x80000000:
                status -= 0x100000000
            stdout = result.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
            stderr = result.stderr.decode("utf-8", errors="replace").replace("\r\n", "\n")
            if expect is not None and (status != expect[0] or stdout != expect[1] or stderr != expect[2]):
                raise RuntimeError(f"command {arguments!r} returned {(status, stdout, stderr)!r}; expected {expect!r}")
            return status, stdout, stderr

        def require_output(arguments, cwd, expected_status, contains, label):
            status, stdout, stderr = run(arguments, cwd)
            if status != expected_status or contains not in stdout + stderr:
                raise RuntimeError(f"{label} failed: {(status, stdout, stderr)!r}")

        status, stdout, _ = run(["help"])
        if status or "vo4c create cli <name>" not in stdout or "vo4c run [--]" not in stdout:
            raise RuntimeError("top-level help did not describe the developer commands")

        status, stdout, stderr = run(["create", "cli", "cli_app"])
        if status or stdout != "Created cli_app\nNext: cd cli_app && vo4c run\n" or stderr:
            raise RuntimeError(f"create cli failed: {(status, stdout, stderr)!r}")
        project = root / "cli_app"
        expected = {
            "vo4.toml": '[package]\nname = "cli_app"\nkind = "application"\n',
            ".gitignore": "build/\n",
        }
        for relative, content in expected.items():
            if (project / relative).read_text(encoding="utf-8") != content:
                raise RuntimeError(f"created {relative} has unexpected content")
        if not (project / "README.md").is_file() or not (project / "src" / "cli_app" / "main.vo4").is_file():
            raise RuntimeError("create cli did not create the documented files")
        for arguments in (["create", "--help"], ["create", "cli", "--help"]):
            status, stdout, stderr = run(arguments)
            if status or stderr or "usage: vo4c create cli" not in stdout:
                raise RuntimeError(f"create help failed: {arguments}")
        status, _, stderr = run(["create", "cli", "café"])
        if status or stderr or not (root / "café" / "src" / "café" / "main.vo4").is_file():
            raise RuntimeError("create cli did not support a Unicode module name")

        sentinel = project / "README.md"
        before = sentinel.read_bytes()
        status, _, _ = run(["create", "cli", "cli_app"])
        if not status or sentinel.read_bytes() != before:
            raise RuntimeError("create cli overwrote an existing project")
        for arguments in (["create"], ["create", "unknown", "x"], ["create", "cli", "bad-name"],
                          ["create", "cli", "--help", "x"]):
            status, _, _ = run(arguments)
            if status != 2:
                raise RuntimeError(f"invalid create arguments were not rejected: {arguments}")

        run(["run"], cwd=project, expect=(0, "Hello, world!\n", ""))
        run(["run", "--"], cwd=project, expect=(0, "Hello, world!\n", ""))
        run(["run", "--", "Ada"], cwd=project, expect=(0, "Hello, Ada!\n", ""))
        run(["run", "--", "two words"], cwd=project, expect=(0, "Hello, two words!\n", ""))
        run(["run", "--", ""], cwd=project, expect=(0, "Hello, !\n", ""))
        run(["run", "--", "Bình"], cwd=project, expect=(0, "Hello, Bình!\n", ""))
        run(["run"], cwd=project / "src" / "cli_app", expect=(0, "Hello, world!\n", ""))
        status, stdout, stderr = run(["run", "--help"], cwd=project)
        if status or stderr or "usage: vo4c run" not in stdout:
            raise RuntimeError("run --help failed")
        for arguments in (["run", "extra"], ["run", "--unknown"]):
            status, _, _ = run(arguments, cwd=project)
            if status != 2:
                raise RuntimeError(f"invalid run arguments were not rejected: {arguments}")
        status, stdout, stderr = run(["run"], cwd=root)
        if status != 1 or stdout or "cannot find vo4.toml" not in stderr:
            raise RuntimeError("run outside a project did not fail clearly")

        source = project / "src" / "cli_app" / "main.vo4"
        source.write_text(
            "module cli_app;\n"
            "import std.console { print };\n"
            "import std.process as process;\n"
            "void main() {\n"
            "    try {\n"
            "        int64 v_count = process.argumentCount();\n"
            "        print(`count:${v_count}`);\n"
            "        int64 v_index = 0;\n"
            "        while (v_index < v_count) {\n"
            "            print(`arg:${process.argumentAt(v_index)}`);\n"
            "            v_index = v_index + 1;\n"
            "        }\n"
            "        process.setExitCode(7);\n"
            "    } catch (process.ProcessError v_error) {\n"
            "        process.setExitCode(1);\n"
            "    }\n"
            "}\n", encoding="utf-8")
        run(["run", "--", "alpha", "", "two words", "Bình"],
            cwd=project, expect=(7, "count:4\narg:alpha\narg:\narg:two words\narg:Bình\n", ""))
        source.write_text("module cli_app; void main() { invalid }\n", encoding="utf-8")
        status, stdout, stderr = run(["run"], cwd=project)
        if status == 0 or stdout or not stderr:
            raise RuntimeError("run executed or hid a failed build")

        library = root / "lib_app"
        (library / "src" / "lib_app").mkdir(parents=True)
        (library / "vo4.toml").write_text('[package]\nname = "lib_app"\nkind = "library"\n', encoding="utf-8")
        (library / "src" / "lib_app" / "main.vo4").write_text("module lib_app;\n", encoding="utf-8")
        status, stdout, stderr = run(["run"], cwd=library)
        if status == 0 or stdout or "requires an application package" not in stderr:
            raise RuntimeError("run accepted a library package")
        print("PASS driver create/run commands", flush=True)
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    main()
