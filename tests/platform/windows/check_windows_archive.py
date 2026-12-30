"""Package just the installation, then exercise its debugger without PATH LLVM."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import subprocess
import sys
import tempfile
import zipfile

ROOT = TESTS.parent
from distribution import file_digest, verify_install
from package_windows_toolchain import verify_toolchain
from release_archive import filename, package as stage_archive


def package(install, output):
    # Keep the legacy smoke command on the same packaging path as CI.
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as directory:
        staged = Path(directory) / filename("windows-x64")
        stage_archive(install, staged)
        staged.replace(output)


def exercise(output):
    with tempfile.TemporaryDirectory(prefix="Meo full ") as directory:
        root = Path(directory)
        with zipfile.ZipFile(output) as archive:
            archive.extractall(root)
        verified = verify_install(root, ROOT)
        print("Compiler", verified["components"]["compiler"]["sha256"])
        env = {key: value for key, value in os.environ.items()
               if not key.upper().startswith(("MEO_", "LLVM", "CLANG", "LLDB"))}
        env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32")
        compiler = root / "meo.exe"
        adapter = root / "llvm/bin/lldb-dap.exe"
        verify_toolchain(root)
        selected = subprocess.check_output([compiler, "debug", "--adapter-path"],
                                           env=env, cwd=root).decode().strip()
        if Path(selected) != adapter:
            raise RuntimeError("unexpected adapter " + selected)
        for suite in ("debug_dap_tests.py", "debug_evaluate_tests.py"):
            subprocess.run([sys.executable, "-B", TESTS / "tooling/debugger" / suite,
                            "--compiler", compiler], cwd=root, env=env, check=True)
        subprocess.run([compiler, "create", "cli", "rollback"], env=env, cwd=root, check=True)
        project = root / "rollback"
        subprocess.run([compiler, "build", "--debug"], env=env, cwd=project, check=True)
        binary = project / "build/debug/rollback.exe"
        before = {p: file_digest(p) for p in (binary, binary.with_suffix(".meodbg.json"))}
        adapter.unlink()
        try:
            verify_toolchain(root)
        except RuntimeError as error:
            if "lldb-dap.exe" not in str(error):
                raise
        else:
            raise RuntimeError("missing adapter escaped manifest validation")
        result = subprocess.run([compiler, "debug", "--dap"], cwd=project, env=env,
                                stdin=subprocess.DEVNULL, capture_output=True, timeout=30)
        if not result.returncode or result.stdout or b"LLDB DAP not found" not in result.stderr:
            raise RuntimeError(f"missing adapter was not diagnosed: {result.stderr!r}")
        if any(file_digest(p) != digest for p, digest in before.items()):
            raise RuntimeError("missing adapter changed prior debug output")
        print("PASS clean Windows archive, no ambient LLVM, missing adapter rollback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--install", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    package(args.install.resolve(), args.output.resolve())
    exercise(args.output.resolve())
