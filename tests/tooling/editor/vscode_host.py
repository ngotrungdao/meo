"""Shared isolated profile for the two real VS Code acceptance suites."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import json
import hashlib
import os
import shutil
import signal
import subprocess
import sys
import tempfile
import zipfile

ROOT = TESTS.parent


def editor_workspace(prefix):
    # Darwin's Unix socket limit includes the profile path and socket name.
    base = "/private/tmp" if sys.platform == "darwin" else None
    return Path(tempfile.mkdtemp(prefix=prefix, dir=base)).resolve()


def retain_report(code, compiler, vsix, report, destination):
    """Keep installed-host receipts without retaining the disposable profile."""
    if destination is None:
        return
    destination = destination.resolve()
    destination.mkdir(parents=True, exist_ok=True)
    shutil.copy2(report, destination / report.name)
    version = run_code(code, ['--version'])
    if version.returncode:
        raise RuntimeError('cannot record VS Code version: ' + version.stderr)
    identity = dict(code=str(code), version=version.stdout.strip(),
                    compiler_sha256=hashlib.sha256(compiler.read_bytes()).hexdigest())
    if vsix and vsix.is_file():
        identity['vsix_sha256'] = hashlib.sha256(vsix.read_bytes()).hexdigest()
    (destination / 'identity.json').write_text(json.dumps(identity, indent=2) + '\n', encoding='utf8')


def default_code():
    if os.name == "nt":
        candidate = (Path(os.environ.get("LOCALAPPDATA", "")) /
                     "Programs/Microsoft VS Code/bin/code.cmd")
        return candidate if candidate.is_file() else None
    found = shutil.which("code")
    return Path(found) if found else None


def code_command(code, args, environment=None):
    env = (environment if environment is not None else os.environ).copy()
    if os.name == "nt" and code.suffix.lower() in (".cmd", ".bat"):
        root = code.parent.parent
        executable = root / "Code.exe"
        cli = root / "resources/app/out/cli.js"
        if not cli.is_file():
            import re
            match = re.search(r'%~dp0([^"\r\n]+cli\.js)', code.read_text(encoding="utf-8"))
            if match:
                cli = (code.parent / match.group(1)).resolve()
        if not executable.is_file() or not cli.is_file():
            raise RuntimeError("VS Code CLI installation is incomplete")
        env["ELECTRON_RUN_AS_NODE"] = "1"
        return [str(executable), str(cli), *args], env
    return [str(code), *args], env


def run_code(code, args, timeout=120):
    command, env = code_command(code, args)
    return subprocess.run(command, env=env, capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=timeout)


def install_profile(code, work, candidate):
    # A release test must fail on a missing/stale VSIX, never rebuild it.
    vsix = candidate.resolve() if candidate else work / "meo.vsix"
    subprocess.run([sys.executable, "-B", ROOT / "scripts/package_vscode_extension.py",
                    "--verify" if candidate else "--output", vsix], cwd=work, check=True)
    with zipfile.ZipFile(vsix) as archive:
        manifest = json.loads(archive.read("extension/package.json"))
        key = manifest["publisher"] + "." + manifest["name"]
        version = manifest["version"]
        profile = ["--extensions-dir", str(work / "extensions"),
                   "--user-data-dir", str(work / "userdata")]
        install = run_code(code, ["--install-extension", str(vsix), *profile, "--force"])
        if install.returncode:
            raise RuntimeError("VSIX install failed: " + install.stdout + install.stderr)
        listed = run_code(code, ["--list-extensions", "--show-versions", *profile])
        if listed.returncode or key+"@"+version not in listed.stdout.splitlines():
            raise RuntimeError("wrong installation: " + listed.stdout + listed.stderr)
        extension = work / "extensions" / (key+"-"+version)
        for name in archive.namelist():
            if not name.startswith("extension/"):
                continue
            path = extension / name[len("extension/"):]
            data = path.read_bytes()
            if name == "extension/package.json":
                # VS Code records installation metadata in some releases.
                installed = json.loads(data)
                installed.pop("__metadata", None)
                if installed != manifest:
                    raise RuntimeError("installed extension manifest differs")
            elif data != archive.read(name):
                raise RuntimeError("installed module differs: " + name)
        print(f"PASS installed {key}@{version} from {vsix}", flush=True)
        return ["--extensionDevelopmentPath", str(extension), *profile]


def run_host(code, args, env, report, timeout):
    if sys.platform == "darwin":
        # Own the isolated application process directly on macOS. The CLI
        # wait marker tracks a window, while extension tests exit Electron.
        import plistlib
        contents = code.resolve().parents[3]
        with (contents / "Info.plist").open("rb") as stream:
            executable = contents / "MacOS" / plistlib.load(stream)["CFBundleExecutable"]
        env = env.copy()
        env.pop("ELECTRON_RUN_AS_NODE", None)
        cmd = [str(executable), "--verbose", *[a for a in args if a != "--wait"]]
    else:
        cmd, env = code_command(code, ["--verbose", *args], env)
    # Drain both pipes while the CLI waits for the isolated window to exit.
    host = subprocess.Popen(cmd, cwd=report.parent, env=env, start_new_session=os.name != "nt",
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                            text=True, encoding="utf-8", errors="replace")
    try:
        out, err = host.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        if os.name == "nt":
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(host.pid)], capture_output=True)
        else:
            try:
                os.killpg(host.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        out, err = host.communicate(timeout=10)
        evidence = report.read_text(encoding="utf8") if report.is_file() else "no report"
        raise RuntimeError(f"VS Code timed out: {evidence}\n{out[-6000:]}\n{err[-3000:]}")
    result = json.loads(report.read_text(encoding="utf-8")) if report.is_file() else {}
    if host.returncode or not result.get("ok"):
        raise RuntimeError(f"VS Code exited {host.returncode}: {json.dumps(result, indent=2)}\n{out}{err}")
    return result
