#!/usr/bin/env python3
"""Install the Meo VSIX and stop on a Meo breakpoint in a real VS Code host."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time


ROOT = Path(__file__).resolve().parents[2]
SOURCE = """module editor_host;

int64 touch(int64 v_input) {
    int64 v_value = v_input + 1;
    return v_value;
}

void main() {
    int64 v_result = touch(1);
    if (v_result == 999) {
        return;
    }
}
"""


def default_code():
    if os.name == "nt":
        candidate = (Path(os.environ.get("LOCALAPPDATA", "")) /
                     "Programs/Microsoft VS Code/bin/code.cmd")
        return candidate if candidate.is_file() else None
    return shutil.which("code")


def run_code(code, args, timeout=120):
    if os.name == "nt" and code.suffix.lower() in (".cmd", ".bat"):
        command = ["cmd", "/c", str(code), *args]
    else:
        command = [str(code), *args]
    return subprocess.run(command, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--code", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    code = args.code.resolve() if args.code else default_code()
    if not code or not Path(code).is_file():
        print("Meo extension-host test requires the VS Code CLI",
              file=sys.stderr)
        return 2
    if os.name != "nt":
        print("Meo VS Code extension-host acceptance currently requires a Windows desktop",
              file=sys.stderr)
        return 2
    work = Path(tempfile.mkdtemp(prefix="meo-vscode-host-"))
    try:
        result = subprocess.run([str(compiler), "create", "cli", "editor_host"],
                                cwd=work, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr)
        project = (work / "editor_host").resolve()
        source = project / "src" / "editor_host" / "main.meo"
        source.write_text(SOURCE, encoding="utf-8")
        breakpoint_line = next(index for index, line in enumerate(
            SOURCE.splitlines(), 1) if "int64 v_value" in line)

        vsix = work / "meo-0.1.0.vsix"
        package = subprocess.run(
            [sys.executable, str(ROOT / "scripts/package_vscode_extension.py"),
             "--output", str(vsix)], cwd=ROOT, capture_output=True, text=True)
        if package.returncode or not vsix.is_file():
            raise RuntimeError("VSIX packaging failed: " + package.stderr)
        extension_dir = work / "extensions"
        user_dir = work / "userdata"
        extension_dir.mkdir()
        user_dir.mkdir()
        installed = run_code(code, ["--install-extension", str(vsix),
                                    "--extensions-dir", str(extension_dir),
                                    "--user-data-dir", str(user_dir), "--force"])
        if installed.returncode:
            raise RuntimeError("VSIX install failed: " + installed.stdout +
                               installed.stderr)
        listed = run_code(code, ["--list-extensions", "--show-versions",
                                 "--extensions-dir", str(extension_dir),
                                 "--user-data-dir", str(user_dir)])
        if listed.returncode or "meo-lang.meo@0.1.0" not in listed.stdout:
            raise RuntimeError("installed extension was not listed: " +
                               listed.stdout + listed.stderr)

        report = work / "extension-host-report.json"
        environment = os.environ.copy()
        environment.update({
            "MEO_TEST_COMPILER": str(compiler),
            "MEO_TEST_PROJECT": str(project),
            "MEO_TEST_SOURCE": str(source),
            "MEO_TEST_BREAKPOINT_LINE": str(breakpoint_line),
            "MEO_EXTENSION_HOST_REPORT": str(report),
        })
        host_args = [
            "--extensionDevelopmentPath", str(extension_dir / "meo-lang.meo-0.1.0"),
            "--extensions-dir", str(extension_dir),
            "--user-data-dir", str(user_dir),
            "--extensionTestsPath", str(ROOT / "tests/vscode/extension_host_test.js"),
            "--disable-workspace-trust", "--skip-welcome", "--skip-release-notes",
            "--disable-updates", "--disable-gpu", "--wait", "--new-window",
        ]
        if os.name == "nt" and code.suffix.lower() in (".cmd", ".bat"):
            command = ["cmd", "/c", str(code), *host_args]
        else:
            command = [str(code), *host_args]
        host = subprocess.Popen(command, cwd=ROOT, env=environment,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True, encoding="utf-8", errors="replace")
        deadline = time.monotonic() + 130
        result = None
        while time.monotonic() < deadline:
            if report.exists():
                try:
                    result = json.loads(report.read_text(encoding="utf-8"))
                except (json.JSONDecodeError, OSError):
                    result = None
                if result and (result.get("ok") or result.get("error")):
                    break
            if host.poll() is not None:
                break
            time.sleep(0.5)
        if report.exists():
            try:
                host.wait(timeout=10)
            except subprocess.TimeoutExpired:
                if os.name == "nt":
                    subprocess.run(["taskkill", "/F", "/T", "/PID", str(host.pid)],
                                   capture_output=True)
                else:
                    host.terminate()
                host.wait(timeout=10)
        else:
            if os.name == "nt":
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(host.pid)],
                               capture_output=True)
            else:
                host.terminate()
            try:
                host.wait(timeout=10)
            except subprocess.TimeoutExpired:
                host.kill()
                host.wait(timeout=10)
        stdout, stderr = host.communicate()
        if not report.exists():
            raise RuntimeError("extension host wrote no report: " +
                               stdout + stderr + "\nwork=" + str(work))
        result = json.loads(report.read_text(encoding="utf-8"))
        if not result.get("ok"):
            raise RuntimeError("extension host test failed: " +
                               json.dumps(result, indent=2) + "\n" +
                               stdout + stderr + "\nwork=" + str(work))
        print("PASS Meo VS Code extension-host acceptance")
        print("installed meo-lang.meo@0.1.0 from VSIX")
        print("stopped on Meo source frame at editor_host.touch:" + str(breakpoint_line))
        print("continued and terminated the debug session")
        shutil.rmtree(work, ignore_errors=True)
    except BaseException:
        print("extension-host evidence retained at " + str(work),
              file=sys.stderr)
        raise
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
