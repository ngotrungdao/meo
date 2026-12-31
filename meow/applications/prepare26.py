"""Create a regular Meo project for one Phase 26 example."""
import argparse
from pathlib import Path
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
PROJECTS = {"notebook": ("sqlite", "notes"), "note_service": ("sqlite", "notes"),
            "workbench": ("sqlite", "notes", "sdl", "nuklear", "nuklear_sdl"),
            "numerical": ("dense",), "inference": ("dense", "genann")}


def create(work, compiler, name, data, gui):
    source = ROOT / "meow/applications" / name
    subprocess.run([compiler, "create", "cli", name], cwd=work, check=True)
    app = work / name
    shutil.copytree(source / "src", app / "src", dirs_exist_ok=True)
    if name == "workbench":
        shutil.copyfile(source / "database.meo", app / "src/workbench/main.meo")
    if name in ("numerical", "inference"):
        shutil.copyfile(ROOT / "meow/applications/numerical/weights.csv", app / "weights.csv")
    shutil.copyfile(source / "meo.toml", app / "meo.toml")
    if name == "workbench":
        with (app / "meo.toml").open("a", encoding="utf8") as stream:
            for pkg in ("sqlite", "notes"):
                stream.write(f'\n{pkg} = {{ path = "vendor/{pkg}" }}\n')
    for pkg in PROJECTS[name]:
        if pkg == "dense":
            base = ROOT / "experiments/cli/ai/packages"
        elif pkg == "notes":
            base = ROOT / "meow/packages"
        elif pkg in ("sqlite", "genann"):
            base = data
        else:
            base = gui
        if base is None:
            raise ValueError(f"missing provider directory for {pkg}")
        shutil.copytree(base / pkg, app / "vendor" / pkg)
    runtimes = []
    if name == "workbench":
        libs = {"win32": ["SDL3.dll"], "linux": ["libSDL3.so.0"],
                "darwin": ["libSDL3.0.dylib", "libmeosdl.dylib"]}[sys.platform]
        runtimes.extend(app / "vendor/sdl/sdk" / lib for lib in libs)
    if sys.platform == "darwin" and "sqlite" in PROJECTS[name]:
        runtimes.append(app / "vendor/sqlite/sdk/libmeosqlite.dylib")
    for lib in runtimes:
        for folder in (app / "build", app / "build/debug"):
            folder.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(lib, folder / lib.name)
    return app


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler", type=Path, required=True)
    p.add_argument("--data", type=Path)
    p.add_argument("--gui", type=Path)
    p.add_argument("project", choices=PROJECTS)
    p.add_argument("work", type=Path)
    a = p.parse_args()
    a.work.mkdir(exist_ok=True, parents=True)
    create(a.work, a.compiler.resolve(), a.project, a.data, a.gui)
