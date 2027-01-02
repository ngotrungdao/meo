#!/usr/bin/env python3
"""Real created-project acceptance checks for the meo test command."""

import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile


APP = """module {name};
import std.console {{ print }};
public int64 add(int64 aValue, int64 bValue) {{ return aValue + bValue; }}
void main() {{ print("APP MAIN"); }}
"""

PASSING = """module {name}_test;
import {name} {{ add }};
public bool test_addition() {{ return add(2, 3) == 5; }}
public bool test_commutative() {{ return add(4, 5) == add(5, 4); }}
"""

FAILING = """module {name}_test;
import {name} {{ add }};
public bool test_addition() {{ return add(2, 3) == 6; }}
public bool test_commutative() {{ return add(4, 5) == add(5, 4); }}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    root = Path(tempfile.mkdtemp(prefix="meo-test-command-"))
    try:
        def run(arguments, cwd):
            result = subprocess.run([str(compiler), *arguments], cwd=cwd,
                                    stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE)
            stdout = result.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
            stderr = result.stderr.decode("utf-8", errors="replace").replace("\r\n", "\n")
            return result.returncode, stdout, stderr

        status, stdout, stderr = run(["create", "cli", "test_demo"], root)
        if status:
            raise RuntimeError(f"create failed: {(status, stdout, stderr)!r}")
        project = root / "test_demo"
        source = project / "src" / "test_demo" / "main.meo"
        source.write_text(APP.format(name="test_demo"), encoding="utf-8")
        test_dir = project / "src" / "test_demo_test"
        test_dir.mkdir()
        test_source = test_dir / "main.meo"
        test_source.write_text(PASSING.format(name="test_demo"), encoding="utf-8")

        expected = (
            "PASS test_demo_test::test_addition\n"
            "PASS test_demo_test::test_commutative\n"
            "PASS test_demo_test\n"
            "meo test: 1 passed, 0 failed\n"
        )
        status, stdout, stderr = run(["test"], project)
        if status or stdout != expected or stderr:
            raise RuntimeError(f"test did not pass cleanly: {(status, stdout, stderr)!r}")
        if "APP MAIN" in stdout:
            raise RuntimeError("meo test executed the application main")
        test_binary = project / "build" / "__meo_test_test_demo_test"
        if not (test_binary.exists() or test_binary.with_suffix(".exe").exists()):
            raise RuntimeError("meo test did not publish a separate test executable")
        if (project / "build" / "test_demo").exists() or \
                (project / "build" / "test_demo.exe").exists():
            raise RuntimeError("meo test replaced the normal application artifact")

        for cwd, arguments in (
            (root, ["test", "test_demo"]),
            (project / "src" / "test_demo", ["test"]),
        ):
            status, stdout, stderr = run(arguments, cwd)
            if status or stdout != expected or stderr:
                raise RuntimeError(
                    f"test path variant failed: {cwd} {arguments} "
                    f"{(status, stdout, stderr)!r}")

        status, stdout, stderr = run(["test", "--help"], project)
        if status or stderr or "usage: meo test [path]" not in stdout:
            raise RuntimeError("test --help failed")
        for arguments in (["test", "one", "two"], ["test", "--unknown"]):
            status, _, stderr = run(arguments, project)
            if status != 2 or "usage: meo test [path]" not in stderr:
                raise RuntimeError(f"invalid test arguments were not rejected: {arguments}")

        status, stdout, stderr = run(["test"], root)
        if status == 0 or stdout or "cannot find meo.toml" not in stderr:
            raise RuntimeError("test outside a project did not fail clearly")

        test_source.write_text(FAILING.format(name="test_demo"), encoding="utf-8")
        status, stdout, stderr = run(["test"], project)
        expected_failure = (
            "FAIL test_demo_test::test_addition\n"
            "PASS test_demo_test::test_commutative\n"
            "FAIL test_demo_test\n"
            "meo test: 0 passed, 1 failed\n"
        )
        if status != 1 or stdout != expected_failure or stderr:
            raise RuntimeError(f"failing test report was wrong: {(status, stdout, stderr)!r}")

        test_source.write_text(
            "module test_demo_test;\n"
            "public int64 test_bad() { return 1; }\n",
            encoding="utf-8",
        )
        status, stdout, stderr = run(["test"], project)
        if status != 1 or "must return bool" not in stderr or \
                "FAIL test_demo_test" not in stdout:
            raise RuntimeError(f"invalid test signature was not rejected: "
                               f"{(status, stdout, stderr)!r}")

        test_source.unlink()
        test_dir.rmdir()
        status, stdout, stderr = run(["test"], project)
        if status != 1 or "no tests found" not in stderr:
            raise RuntimeError(f"no-test project did not fail clearly: "
                               f"{(status, stdout, stderr)!r}")

        status, stdout, stderr = run(["run"], project)
        if status or "APP MAIN" not in stdout or "PASS test_demo_test" in stdout:
            raise RuntimeError(f"normal run was affected by the test structure: "
                               f"{(status, stdout, stderr)!r}")
    finally:
        shutil.rmtree(root, ignore_errors=True)
    print("PASS meo test discovery, runner, failure reports and path handling")


if __name__ == "__main__":
    main()
