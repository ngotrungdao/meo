"""Offline desktop GUI starter. Run the host-specific .pyz with Python 3.9+."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import shlex
import shutil
import subprocess
import sys
import tempfile
from zipfile import BadZipFile, ZipFile

VERSION = "0.4.0"
RUNTIMES = {
    "windows-x64": ("SDL3.dll",),
    "linux-x64": ("libSDL3.so.0",),
    "macos-arm64": ("libSDL3.0.dylib", "libmeosdl.dylib"),
}
NOTICES = ("LICENSE", "vendor/sdl/sdk/LICENSE.txt", "vendor/nuklear/native/nuklear.h")
DEPENDENCIES = """
[dependencies]
nuklear = { path = "vendor/nuklear" }
sdl = { path = "vendor/sdl" }
nuklear_sdl = { path = "vendor/nuklear_sdl" }
"""


def host():
    arch = platform.machine().lower()
    if arch in ("amd64", "x86_64"):
        if sys.platform == "win32":
            return "windows-x64"
        if sys.platform == "linux":
            return "linux-x64"
    if sys.platform == "darwin" and arch == "arm64":
        return "macos-arm64"
    raise ValueError(f"unsupported GUI host {sys.platform}/{arch}")


def compiler_version(compiler):
    return subprocess.check_output([compiler, "--version"], text=True).strip()


def digest(data):
    return hashlib.sha256(data).hexdigest()


def fresh(path):
    if path.exists() or path.is_symlink():
        raise FileExistsError(f"{path}: choose a new directory, existing files were preserved")


def validate(kit, compiler):
    meta = json.loads(kit.read("kit.json"))
    if meta["version"] != VERSION or meta["host"] != host():
        raise ValueError(f"expected GUI kit {VERSION} for {host()}")
    if meta["compiler"] != compiler_version(compiler):
        raise ValueError(f"stale GUI kit, expected compiler {meta['compiler']}")
    files = meta["files"]
    required = {*NOTICES, "main.meo", "README.md", "__main__.py"}
    required.update("vendor/sdl/sdk/" + name for name in RUNTIMES[host()])
    names = kit.namelist()
    for name in sorted(required):
        if name not in files or name not in names:
            raise ValueError(f"{name}: missing kit input")
    if len(names) != len(files) + 1 or set(names) != set(files) | {"kit.json"}:
        raise ValueError("missing or duplicate kit files")
    for name, expected in files.items():
        path = PurePosixPath(name)
        if (not path.parts or path.is_absolute() or ".." in path.parts or path.as_posix() != name
                or "\\" in name or ":" in name or digest(kit.read(name)) != expected):
            raise ValueError(f"{name}: invalid kit input")
    return meta


def launcher(path, command, directory):
    # Scope the Linux loader search to the child. Keep the caller's cwd.
    path.write_text(
        '#!/bin/sh\nset -eu\n'
        'root=$(CDPATH= cd -P -- "$(dirname -- "$0")" && pwd)\n'
        'case "$root" in *:*|*";"*) echo "unsupported loader path: $root" >&2; exit 1;; esac\n'
        f'export LD_LIBRARY_PATH="$root{directory}"\n'
        f'exec {command} "$@"\n', encoding="utf8")
    path.chmod(0o755)


def runtime_paths(root):
    for name in RUNTIMES[host()]:
        yield root / "vendor/sdl/sdk" / name


def restore(root):
    if sys.platform == "linux":
        return
    # Never replace a different runtime underneath a published executable.
    missing = []
    for folder in (root / "build", root / "build/debug"):
        if folder.is_symlink():
            raise ValueError(f"{folder}: expected an ordinary build directory")
        for src in runtime_paths(root):
            dst = folder / src.name
            if dst.is_symlink() or (dst.exists() and dst.read_bytes() != src.read_bytes()):
                raise ValueError(f"{dst}: stale runtime, use a fresh project")
            if not dst.exists():
                missing.append((src, dst))
    for src, dst in missing:
        dst.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=dst.parent) as tmp:
            candidate = Path(tmp) / src.name
            shutil.copy2(src, candidate)
            os.link(candidate, dst)


def create(kit, meta, compiler, name):
    if not name.isidentifier():
        raise ValueError("expected a single project name")
    target = Path.cwd() / name
    fresh(target)
    with tempfile.TemporaryDirectory(dir=target.parent) as tmp:
        # Meo remains authoritative for names and the project layout.
        subprocess.run([compiler, "create", "cli", name], cwd=tmp,
                       stdout=subprocess.DEVNULL, check=True)
        app = Path(tmp) / name
        with (app / "meo.toml").open("a", encoding="utf8") as out:
            out.write(DEPENDENCIES)
        for entry in meta["files"]:
            if entry.startswith("vendor/") or entry in ("LICENSE", "README.md"):
                dest = app / entry
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(kit.read(entry))
        template = kit.read("main.meo").decode("utf8")
        (app / "src" / name / "main.meo").write_text(
            template.replace("module starter;", f"module {name};", 1), encoding="utf8")
        (app / "gui.lock").write_bytes(kit.read("kit.json"))
        if sys.platform == "linux":
            launcher(app / "gui.sh", '"${MEO:-meo}"', "/vendor/sdl/sdk")
        restore(app)
        subprocess.run([compiler, "check"], cwd=app, check=True)
        fresh(target)
        app.rename(target)
    command = "./gui.sh" if sys.platform == "linux" else "meo"
    print(f"Created {target}\nNext: cd {name} && {command} run")


def verify_project(kit, meta, root):
    if (root / "gui.lock").read_bytes() != kit.read("kit.json"):
        raise ValueError("gui.lock: kit mismatch, use the matching kit or create a fresh project")
    for name, expected in meta["files"].items():
        if name.startswith("vendor/") or name == "LICENSE":
            path = root / name
            if path.is_symlink() or digest(path.read_bytes()) != expected:
                raise ValueError(f"{path}: stale project input")


def deploy(root, compiler, destination):
    fresh(destination)
    # The driver owns locking, the build and executable publication.
    result = subprocess.check_output([compiler, "build"], cwd=root, text=True)
    binary = Path(result.strip())
    if not binary.is_file() or binary.is_symlink() or binary.resolve().parent != root / "build":
        raise ValueError(f"unexpected build output {result!r}")
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        stage = Path(tmp) / "release"
        stage.mkdir()
        for source in (binary, *runtime_paths(root)):
            shutil.copy2(source, stage / source.name)
        notices = stage / "notices"
        notices.mkdir()
        for name in NOTICES:
            shutil.copy2(root / name, notices / Path(name).name)
        if sys.platform == "linux":
            launcher(stage / "start.sh", '"$root"/' + shlex.quote(binary.name), "")
        fresh(destination)
        stage.rename(destination)
    print(f"Deployed {destination}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=os.environ.get("MEO", "meo"))
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("create").add_argument("name")
    commands.add_parser("restore")
    commands.add_parser("deploy").add_argument("destination", type=Path)
    args = parser.parse_args()
    compiler = shutil.which(args.compiler)
    if not compiler:
        parser.error(f"{args.compiler}: Meo compiler not found")
    compiler = Path(compiler).resolve()
    root = Path.cwd()
    try:
        with ZipFile(sys.argv[0]) as kit:
            meta = validate(kit, compiler)
            if args.action == "create":
                create(kit, meta, compiler, args.name)
                return
            verify_project(kit, meta, root)
            if args.action == "restore":
                restore(root)
                print("Verified GUI package and restored missing runtime files")
            else:
                deploy(root, compiler, args.destination.absolute())
    except subprocess.CalledProcessError as error:
        raise SystemExit(error.returncode) from None
    except (OSError, BadZipFile, ValueError, KeyError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
