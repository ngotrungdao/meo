"""Stage a checked offline Nuklear package with bindings for the reviewed shim."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent
PIN = "96f1383bebb3c0a7eb167a79d3b614c1550dc280f6ba810d3a99f6f9f87409c1"
TYPES = {"int64_t": "int64", "double": "float64"}
RELEASES = {"mn_storage": "mn_release", "mn_open": "mn_drop"}
FEATURES = ("NK_INCLUDE_FIXED_TYPES", "NK_INCLUDE_VERTEX_BUFFER_OUTPUT", "NK_UINT_DRAW_INDEX")


def generate(header, inventory):
    # The adapter uses one declaration per line. Reject new pointer roles
    # until their ownership and bounds are reviewed here.
    out = ["module nuklear;", ""]
    calls = set()
    for line in header.splitlines():
        if line.startswith("struct ") and "{" in line:
            name, members = line.split(" { ")
            out.append(f'extern "C" {name} {{')
            for decl in members.removesuffix("; };").split("; "):
                kind, names = decl.split(" ", 1)
                for field in names.split(", "):
                    out.append(f'    {TYPES[kind]} v_{field} as "{field}";')
            out.append("}")
            continue
        if "mn_" not in line or line.lstrip().startswith(("/*", "*")):
            continue
        result, name, args = re.fullmatch(r"(.+?)(mn_\w+)\((.*)\);", line).groups()
        calls.add(name)
        if name in RELEASES and result == "uint8_t *":
            ret = "c_owned uint8"
        elif result.strip() in ("struct MnFrame", "struct MnBatch", "struct MnRect",
                               "struct MnRows", "struct MnField", "struct MnNumber", "struct MnChannels",
                               "struct MnKeys", "struct MnPointer", "struct MnHit", "struct MnScroll"):
            ret = result.strip().split()[1]
        else:
            ret = {"void": "void", "int64_t": "int64"}[result.strip()]
        params = []
        for param in args.split(", "):
            kind, field = re.fullmatch(r"(.+?)(\w+)$", param).groups()
            kind = kind.rstrip()
            if kind == "void *" and field == "bytes" and "int64_t capacity" in args:
                spelling = "nativebuffer"
            elif kind == "void *" and field in ("ctx", "storage"):
                spelling = "nativeresource"
            elif kind == "uint8_t *" and name in RELEASES.values():
                spelling = "c_inout uint8"
            else:
                spelling = {**TYPES, "const char *": "cstring"}[kind]
            params.append(f"{spelling} v_{field}")
        out.append(f'extern "C" {ret} {name}({", ".join(params)});')
    if calls != {name for name in inventory if name.startswith("mn_")}:
        raise ValueError("meo-bind inventory and reviewed header disagree")
    return "\n".join(out) + "\n"


def stage(header, compiler, destination):
    if destination.exists() or destination.is_symlink():
        raise FileExistsError("choose a new package directory")
    vendor = header.read_bytes()
    if hashlib.sha256(vendor).hexdigest() != PIN:
        raise ValueError("expected the pinned Nuklear v4.13.4 header")
    manifest = (ROOT / "meo.toml").read_text(encoding="utf8")
    expected = "defines = { " + ", ".join(f"{name} = 1" for name in FEATURES) + " }"
    if [line for line in manifest.splitlines() if "NK_" in line] != [expected]:
        raise ValueError("unreviewed Nuklear feature configuration")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        work = Path(tmp).resolve()
        shutil.copyfile(ROOT / "native/ui.h", work / "ui.h")
        tool = compiler.with_name("meo-bind" + compiler.suffix)
        env = os.environ.copy()
        env.pop("MEO_CLANG", None)
        subprocess.run([tool, "--root", work, "inspect", "ui.h", "review.json"],
                       cwd=work, check=True, env=env)
        api = json.loads((work / "review.json").read_text(encoding="utf8"))["discovery"]["api"]
        bindings = generate((work / "ui.h").read_text(), api)
        pkg = work / "nuklear"
        shutil.copytree(ROOT / "native", pkg / "native")
        shutil.copytree(ROOT / "src", pkg / "src")
        (pkg / "meo.toml").write_text(manifest, encoding="utf8")
        (pkg / "native/nuklear.h").write_bytes(vendor)
        (pkg / "src/nuklear/bindings.meo").write_text(bindings, encoding="utf8")
        pkg.rename(destination)
        print("PASS pinned header and", bindings.count(" mn_"), "reviewed bindings")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("header", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    stage(args.header, args.compiler.resolve(), args.destination)
