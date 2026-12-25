#!/usr/bin/env python3
"""Install the Meo VSIX and validate inline diagnostics/definition/hover in VS Code."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time

from check_meo_extension_host import default_code, run_code


ROOT = Path(__file__).resolve().parents[2]
MAIN = """module lsp_editor;

void main() {
    int64 v_total = add(2);
    if (v_total == 999) {
        return;
    }
}
"""
HELPER = """module lsp_editor;

int64 add(int64 v_a) {
    return v_a + 1;
}
"""
MAIN2 = """module lsp_second;

void main() {
    int64 v_second = double_value(5);
    if (v_second == 999) {
        return;
    }
}
"""
HELPER2 = """module lsp_second;

int64 double_value(int64 v_a) {
    return v_a * 2;
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--code", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    code = args.code.resolve() if args.code else default_code()
    if not code or not Path(code).is_file():
        print("Meo LSP extension-host test requires the VS Code CLI", file=sys.stderr)
        return 2
    if os.name != "nt":
        print("Meo VS Code LSP extension-host acceptance currently requires a Windows desktop",
              file=sys.stderr)
        return 2
    work = Path(tempfile.mkdtemp(prefix="meo-vscode-lsp-host-"))
    try:
        result = subprocess.run([str(compiler), "create", "cli", "lsp_editor"],
                                cwd=work, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError("create failed: " + result.stderr)
        project = (work / "lsp_editor").resolve()
        source = project / "src" / "lsp_editor" / "main.meo"
        helper = project / "src" / "lsp_editor" / "helper.meo"
        source.write_bytes(MAIN.encode("utf-8"))
        helper.write_bytes(HELPER.encode("utf-8"))
        second_result = subprocess.run(
            [str(compiler), "create", "cli", "lsp_second"],
            cwd=work, capture_output=True, text=True)
        if second_result.returncode:
            raise RuntimeError("second project create failed: " + second_result.stderr)
        second_project = (work / "lsp_second").resolve()
        second_source = second_project / "src" / "lsp_second" / "main.meo"
        second_helper = second_project / "src" / "lsp_second" / "helper.meo"
        second_source.write_bytes(MAIN2.encode("utf-8"))
        second_helper.write_bytes(HELPER2.encode("utf-8"))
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
            raise RuntimeError("VSIX install failed: " + installed.stdout + installed.stderr)
        listed = run_code(code, ["--list-extensions", "--show-versions",
                                 "--extensions-dir", str(extension_dir),
                                 "--user-data-dir", str(user_dir)])
        if listed.returncode or "meo-lang.meo@0.1.0" not in listed.stdout:
            raise RuntimeError("installed extension was not listed: " +
                               listed.stdout + listed.stderr)
        report = work / "lsp-extension-host-report.json"
        environment = os.environ.copy()
        environment.update({
            "MEO_TEST_COMPILER": str(compiler),
            "MEO_TEST_PROJECT": str(project),
            "MEO_TEST_MAIN": str(source),
            "MEO_TEST_HELPER": str(helper),
            "MEO_TEST_MAIN2": str(second_source),
            "MEO_TEST_HELPER2": str(second_helper),
            "MEO_EXTENSION_HOST_REPORT": str(report),
        })
        host_args = [
            "--extensionDevelopmentPath", str(extension_dir / "meo-lang.meo-0.1.0"),
            "--extensions-dir", str(extension_dir),
            "--user-data-dir", str(user_dir),
            "--extensionTestsPath", str(ROOT / "tests/vscode/lsp_extension_host_test.js"),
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
        deadline = time.monotonic() + 170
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
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(host.pid)],
                               capture_output=True)
                host.wait(timeout=10)
        else:
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(host.pid)],
                           capture_output=True)
            try:
                host.wait(timeout=10)
            except subprocess.TimeoutExpired:
                host.kill()
                host.wait(timeout=10)
        stdout, stderr = host.communicate()
        if not report.exists():
            raise RuntimeError("LSP extension host wrote no report: " +
                               stdout + stderr + "\nwork=" + str(work))
        result = json.loads(report.read_text(encoding="utf-8"))
        if not result.get("ok"):
            raise RuntimeError("LSP extension host test failed: " +
                               json.dumps(result, indent=2) + "\n" +
                               stdout + stderr + "\nwork=" + str(work))
        print("PASS Meo VS Code LSP extension-host acceptance")
        print("installed meo-lang.meo@0.1.0 from VSIX")
        print("diagnostics, definition, typed hover, multi-root and restart recovery verified")
        shutil.rmtree(work, ignore_errors=True)
    except BaseException:
        print("LSP extension-host evidence retained at " + str(work), file=sys.stderr)
        raise
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
