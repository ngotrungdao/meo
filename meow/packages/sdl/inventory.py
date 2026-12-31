"""Produce compact meo-bind input for the SDL calls used by bridge.c."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import shutil
import tempfile


def inspect(tool, path, names):
    report = path.with_suffix(".json")
    subprocess.run([tool, "--root", path.parent, "inspect", path.name, report.name,
                    "--symbols", *sorted(names)], cwd=path.parent, check=True)
    actual = json.loads(report.read_text(encoding="utf8"))["discovery"]["api"]
    if not names.issubset(actual):
        raise ValueError(f"missing from inventory: {names.difference(actual)}")
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler", required=True, type=Path)
    p.add_argument("--package", required=True, type=Path)
    p.add_argument("--out", required=True, type=Path)
    args = p.parse_args()
    compiler = args.compiler.resolve()
    tool = compiler.with_name("meo-bind" + compiler.suffix)
    package = args.package.resolve()
    include = package / "sdk/include"
    code = (package / "native/bridge.c").read_text(encoding="utf8")
    for name in ("triangles.h", "mobile.h"):
        code += (package / "native" / name).read_text(encoding="utf8")
    macros = {"SDL_VERSIONNUM", "SDL_WINDOWPOS_CENTERED_DISPLAY", "SDL_min", "SDL_max"}
    calls = set(re.findall(r"\b(SDL_[A-Za-z0-9_]+)\(", code)) - macros
    prototypes = {}
    for path in sorted((include / "SDL3").glob("*.h")):
        # SDL_RenderGeometry wraps its parameter list over several lines.
        content = re.sub(r",\n[ \t]+", ", ", path.read_text(encoding="utf8"))
        for line in content.splitlines():
            match = re.match(r"extern SDL_DECLSPEC (.+?) SDLCALL (SDL_\w+)\((.*)\);$", line)
            if match and match[2] in calls:
                params = match[3].replace("SDL_OUT_Z_CAP(dst_bytes) ", "")
                # Keep one named type across Clang's bool and _Bool spellings.
                result = "MsdlBool" if match[1] == "bool" else match[1]
                prototypes[match[2]] = f"{result} {match[2]}({params});"
    if calls != set(prototypes):
        raise ValueError(f"review missing signatures: {calls.difference(prototypes)}")
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        projection = root / "used.h"
        projection.write_text("""#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
typedef _Bool MsdlBool;
typedef uint8_t Uint8;
typedef uint32_t Uint32;
typedef int32_t Sint32;
typedef uint32_t SDL_InitFlags;
typedef uint32_t SDL_WindowID;
typedef uint32_t SDL_DisplayID;
typedef uint64_t SDL_WindowFlags;
typedef struct SDL_Window SDL_Window;
typedef struct SDL_Renderer SDL_Renderer;
typedef struct SDL_Texture SDL_Texture;
typedef struct SDL_Vertex SDL_Vertex;
typedef enum SDL_ScaleMode SDL_ScaleMode;
typedef enum SDL_PixelFormat SDL_PixelFormat;
typedef enum SDL_TextureAccess SDL_TextureAccess;
typedef struct SDL_Surface SDL_Surface;
typedef struct SDL_Rect SDL_Rect;
typedef struct SDL_FRect SDL_FRect;
typedef union SDL_Event SDL_Event;
typedef bool (*SDL_EventFilter)(void *, SDL_Event *);
""" + "\n".join(prototypes.values()) + "\n", encoding="utf8")
        # Detect ABI drift by comparing both declarations in the same Clang unit.
        check = root / "verify.c"
        check.write_text('#define SDL_MAIN_HANDLED 1\n#include <SDL3/SDL.h>\n'
                         '#include <SDL3/SDL_main.h>\n#include "used.h"\n')
        cc = ["/usr/bin/clang"]
        if compiler.suffix == ".exe":
            cc = [compiler.parent / "llvm/bin/clang.exe", "--no-default-config",
                  "--target=x86_64-w64-windows-gnu", "--sysroot=" + str(compiler.parent / "mingw")]
        subprocess.run([*cc, "-I", include, "-fsyntax-only", check], cwd=root, check=True)
        bridge = root / "bridge.h"
        shutil.copyfile(package / "native/bridge.h", bridge)
        exports = set(re.findall(r"\b(msdl_\w+)\(", bridge.read_text()))
        reports = [inspect(tool, projection, calls), inspect(tool, bridge, exports)]
        generated = json.loads(reports[0].read_text(encoding="utf8"))["declarations"]
        version = generated["SDL_GetVersion"].splitlines()[-1]
        if version not in (package / "src/sdl/api.meo").read_text(encoding="utf8").splitlines():
            raise ValueError("review SDL_GetVersion against the Meo import")
        args.out.mkdir(parents=True)
        for file in (projection, bridge, *reports):
            shutil.copy2(file, args.out / file.name)
        print(f"PASS {len(calls)} SDL calls, {len(exports)} adapter declarations")


if __name__ == "__main__":
    main()
