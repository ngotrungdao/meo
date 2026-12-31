"""Reject oversized recovery records before mutating a real CLI project."""
import argparse
import hashlib
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[3]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--tool", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    tool = (args.tool or ROOT / "tools/packages/build" / ("meopackage.exe" if os.name == "nt" else "meopackage")).resolve()
    env = os.environ.copy()
    env["MEO_PACKAGE_TOOL"] = str(tool)
    parent = ROOT / "build/shared-packages" if os.name == "nt" else Path(tempfile.gettempdir())
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="journal-budget-", dir=parent) as directory:
        work = Path(directory)
        env["MEO_PACKAGE_CACHE"] = str(work / "cache")

        def run(arguments, cwd=work, success=True):
            result = subprocess.run(list(map(str, arguments)), cwd=cwd, env=env, capture_output=True, timeout=180)
            assert (result.returncode == 0) == success, (arguments, result.stdout[-1000:], result.stderr[-1000:])
            assert b"ALARM" not in result.stderr and b"release failed" not in result.stderr
            return result

        if args.tool is None:
            run([compiler, "build", "--locked", "--offline"], ROOT / "tools/packages")
        run([compiler, "create", "cli", "app"])
        project = work / "app"
        run([compiler, "package", "get"], project)
        assert run([compiler, "run"], project).stdout.strip() == b"Hello, world!"
        source_lock, graph_lock = project / "meo.sources.lock", project / "meo.lock"
        original_source, original_graph = source_lock.read_bytes(), graph_lock.read_bytes()
        padding = b"#" + b"x" * (8 * 1024 * 1024) + b"\n"
        source_lock.write_bytes(original_source + padding)
        graph_lock.write_bytes(original_graph + padding)
        paths = [project / "meo.toml", source_lock, graph_lock, project / "build" / ("app.exe" if os.name == "nt" else "app")]
        before = [hashlib.sha256(path.read_bytes()).digest() for path in paths]
        rejected = run([compiler, "package", "get", "--locked", "--offline"], project, False)
        assert b"transaction recovery backup limit" in rejected.stderr, rejected.stderr[-1000:]
        assert not (project / ".meo/package-transaction.toml").exists()
        assert [hashlib.sha256(path.read_bytes()).digest() for path in paths] == before
        source_lock.write_bytes(original_source)
        graph_lock.write_bytes(original_graph)
        run([compiler, "package", "get", "--locked", "--offline"], project)
        assert run([compiler, "run"], project).stdout.strip() == b"Hello, world!"
        print("PASS oversized combined recovery journal rejected before writes; project, locks and executable preserved")


if __name__ == "__main__":
    main()
