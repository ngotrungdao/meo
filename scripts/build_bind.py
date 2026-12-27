"""Build the optional standalone C author executable with Clang."""
import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / "tools/bind"
WIN = os.name == "nt"
EXE = ".exe" if WIN else ""


def build(output, clang, work, incremental=False, sanitize=False):
    def run(*args):
        subprocess.run(args, cwd=ROOT, check=True)

    work.mkdir(parents=True, exist_ok=True)
    for script, name in [("compile_rules", "rules"), ("path_keys", "paths"), ("sample_data", "samples")]:
        temp = work / (name + ".tmp")
        include = work / (name + ".inc")
        run(sys.executable, "-B", SRC / (script + ".py"), temp)
        if not include.exists() or temp.read_bytes() != include.read_bytes():
            temp.replace(include)
        else:
            temp.unlink()
    flags = [clang]
    link = []
    if WIN:
        sysroot = clang.parents[2] / "mingw" if clang.parents[1].name == "llvm" else clang.parents[1]
        flags.extend(["--no-default-config", "--target=x86_64-w64-windows-gnu",
                      "--sysroot=" + str(sysroot)])
        link.extend(["--ld-path=" + str(clang.with_name("ld.lld.exe")), "-rtlib=libgcc",
                     "-stdlib=libstdc++", "-static", "-municode", "-lwinpthread", "-lbcrypt"])
    elif sys.platform.startswith("linux"):
        link.extend(["-l:libcrypto.so.3", "-fuse-ld=lld"])
    if sanitize:
        flags.extend(["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-g"])
    includes = ["-I" + str(p) for p in (work, ROOT / "driver/common", ROOT / "third_party/tomlc17")]
    objects = []
    for src in [ROOT / "driver/common/json.c", ROOT / "third_party/tomlc17/tomlc17.c",
                *sorted(SRC.glob("*.cpp"))]:
        obj = work / (src.stem + ".o")
        objects.append(obj)
        cxx = src.suffix == ".cpp"
        deps = [src, *(SRC.glob("*.hpp") if cxx else src.parent.glob("*.h"))]
        if src.stem in ("rules", "samples", "paths"):
            deps.append(work / (src.stem + ".inc"))
        if incremental and obj.exists() and all(p.stat().st_mtime < obj.stat().st_mtime for p in deps):
            continue
        run(*flags, *includes, "-std=c++17" if cxx else "-std=gnu99",
            "-O0" if incremental else "-O1", "-c", src, "-o", obj)
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        temp = Path(folder) / output.name
        run(*flags, "--driver-mode=g++", *objects, *link, "-o", temp)
        run(temp, "--help")
        temp.replace(output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, default=ROOT / "dist" / ("meo-bind" + EXE))
    parser.add_argument("--clang", type=Path, default=ROOT / "dist/llvm/bin/clang.exe" if WIN else
                        shutil.which("clang") or "/usr/bin/clang")
    parser.add_argument("--development", type=Path, help="reuse unoptimized objects in a private build directory")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as folder:
        build(args.output.resolve(), args.clang.resolve(), (args.development or Path(folder)).resolve(),
              bool(args.development), args.sanitize)


if __name__ == "__main__":
    main()
