#!/usr/bin/env python3
"""Real created-project acceptance/rejection checks for the meo check command."""

import argparse
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def snapshot(root):
    return {
        path.relative_to(root).as_posix(): path.read_bytes()
        for path in root.rglob("*") if path.is_file()
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    root = Path(tempfile.mkdtemp(prefix="meo-check-command-"))
    try:
        def run(arguments, cwd):
            result = subprocess.run([str(compiler), *arguments], cwd=cwd,
                                    stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE)
            stdout = result.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
            stderr = result.stderr.decode("utf-8", errors="replace").replace("\r\n", "\n")
            return result.returncode, stdout, stderr

        status, stdout, stderr = run(["create", "cli", "check_demo"], root)
        if status or stdout != "Created check_demo\nNext: cd check_demo && meo run\n" or stderr:
            raise RuntimeError(f"create failed: {(status, stdout, stderr)!r}")
        project = root / "check_demo"
        source = project / "src" / "check_demo" / "main.meo"
        original_source = source.read_text(encoding="utf-8")
        before = snapshot(project)

        status, stdout, stderr = run(["check"], project)
        if status or stdout or stderr:
            raise RuntimeError(f"check rejected a valid created project: {(status, stdout, stderr)!r}")
        if snapshot(project) != before or (project / "build").exists():
            raise RuntimeError("check created or changed project artifacts")

        for cwd, arguments in (
            (root, ["check", "check_demo"]),
            (project / "src" / "check_demo", ["check"]),
            (root, ["check", str(source)]),
        ):
            status, stdout, stderr = run(arguments, cwd)
            if status or stdout or stderr or snapshot(project) != before:
                raise RuntimeError(f"check path variant failed: {cwd} {arguments} "
                                   f"{(status, stdout, stderr)!r}")

        status, stdout, stderr = run(["check", "--help"], project)
        if status or stderr or "usage: meo check [path]" not in stdout:
            raise RuntimeError("check --help failed")
        for arguments in (["check", "one", "two"], ["check", "--unknown"]):
            status, _, stderr = run(arguments, project)
            if status != 2 or "usage: meo check [path]" not in stderr:
                raise RuntimeError(f"invalid check arguments were not rejected: {arguments}")

        status, stdout, stderr = run(["check"], root)
        if status == 0 or stdout or "cannot find meo.toml" not in stderr:
            raise RuntimeError("check outside a project did not fail clearly")

        solo = root / "solo.meo"
        solo.write_text("module solo;\nvoid main() { }\n", encoding="utf-8")
        status, stdout, stderr = run(["check", "solo.meo"], root)
        if status or stdout or stderr:
            raise RuntimeError(f"check rejected a standalone source: {(status, stdout, stderr)!r}")

        status, stdout, stderr = run(["build"], project)
        if status or stderr or not (project / "build").is_dir():
            raise RuntimeError(f"normal build failed for the accepted project: {(status, stdout, stderr)!r}")
        shutil.rmtree(project / "build")

        source.write_text(
            "module check_demo;\n"
            "void main() {\n"
            "    int64 badValue = missing_value;\n"
            "}\n",
            encoding="utf-8",
        )
        status, stdout, stderr = run(["check"], project)
        if status == 0 or stdout or not stderr.strip():
            raise RuntimeError(f"check accepted a broken created project: {(status, stdout, stderr)!r}")
        if (project / "build").exists():
            raise RuntimeError("failed check left a build directory")
        check_first = stderr.splitlines()[0]

        status, stdout, build_stderr = run(["build"], project)
        if status == 0 or not build_stderr.strip():
            raise RuntimeError(f"build accepted the same broken project: {(status, stdout, build_stderr)!r}")
        build_first = build_stderr.splitlines()[0]
        if check_first != build_first:
            raise RuntimeError(
                "check/build first diagnostic mismatch:\n"
                f"check: {check_first!r}\nbuild: {build_first!r}"
            )

        source.write_text(original_source, encoding="utf-8")
        status, stdout, stderr = run(["check"], project)
        if status or stdout or stderr:
            raise RuntimeError(f"check rejected the restored project: {(status, stdout, stderr)!r}")
    finally:
        shutil.rmtree(root, ignore_errors=True)
    print("PASS meo check project/source acceptance and diagnostics")


if __name__ == "__main__":
    main()
