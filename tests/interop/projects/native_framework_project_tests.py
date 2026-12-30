"""Exercise a native offscreen widget and SDK framework settings across packages.

On macOS, set MEO_CLANG=/usr/bin/clang and SDKROOT to an absolute SDK
directory for the external variant. Otherwise use the bundled toolchain.
"""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_delivery_tests import WINDOWS, example, run
from tests.interop.projects.native_project_tests import EXTERN, MAC, digest, indexed_archive, project_files, published, put
from tests.stdlib.packages.package_independence_tests import consume, package


FRAMEWORKS = ["CoreGraphics", "CoreFoundation", "AppKit", "Metal"]
MISSING = "MissingMeoWidgetFramework"

# Draw an opaque red 2x2 button on a transparent 4x4 surface. Do not open
# a window or require a logged-in desktop, display server or GPU.
DRAW = r"""
#ifdef __APPLE__
#include <CoreGraphics/CoreGraphics.h>

typedef struct {
    int spaces, released_spaces, contexts, released_contexts;
} Ledger;

static int render(unsigned char *rgba, int stop, Ledger *ledger) {
    int result = -1;
    CGContextRef ctx = NULL;
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    if (!space) return -1;
    ++ledger->spaces;
    if (stop == 1) { result = 1; goto done; }
    ctx = CGBitmapContextCreate(rgba, 4, 4, 8, 16, space,
                                kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
    if (!ctx) goto done;
    ++ledger->contexts;
    if (stop == 2) { result = 2; goto done; }
    CGContextSetRGBFillColor(ctx, 1, 0, 0, 1);
    CGContextFillRect(ctx, CGRectMake(1, 1, 2, 2));
    CGContextFlush(ctx);
    result = 0;
done:
    if (ctx) { CGContextRelease(ctx); ++ledger->released_contexts; }
    CGColorSpaceRelease(space);
    ++ledger->released_spaces;
    return result;
}
#endif

int draw_button(void) {
    unsigned char rgba[64] = {0};
#ifdef __APPLE__
    Ledger ledger = {0};
    for (int stop = 2; stop >= 0; --stop) {
        if (render(rgba, stop, &ledger) != stop ||
            ledger.spaces != ledger.released_spaces ||
            ledger.contexts != ledger.released_contexts) return -1;
    }
    if (ledger.spaces != 3 || ledger.contexts != 2) return -2;
#else
    for (int y = 1; y <= 2; ++y)
        for (int x = 1; x <= 2; ++x) {
            int i = 4 * (4*y + x);
            rgba[i] = rgba[i+3] = 255;
        }
#endif
    int count = 0;
    for (int p = 0; p < 16; ++p) {
        int red = p == 5 || p == 6 || p == 9 || p == 10;
        unsigned char *pixel = &rgba[4*p];
        if (pixel[0] != 255*red || pixel[1] || pixel[2] || pixel[3] != 255*red) return -3;
        count += red;
    }
    return count;
}
"""

READY = r"""
#ifdef __APPLE__
#include <CoreFoundation/CFString.h>
#endif
int widget_ready(void) {
#ifdef __APPLE__
    if (!CFStringGetTypeID()) return -100;
#endif
    return 1;
}
"""


def mac_sdk(root, compiler, env):
    external = env.get("MEO_CLANG") == "/usr/bin/clang" and "SDKROOT" in env
    if external:
        cc, sdk = Path(env["MEO_CLANG"]), Path(env["SDKROOT"])
        if not sdk.is_absolute():
            raise RuntimeError("The external SDKROOT must be absolute")
        sdk = sdk.resolve(strict=True)
        env["SDKROOT"] = str(sdk)
    else:
        env.pop("MEO_CLANG", None)
        env.pop("SDKROOT", None)
        cc = compiler.parent / "llvm/bin/clang"
        sdk = compiler.parent / "llvm/sysroot/MacOSX.sdk"
    settings = json.loads((sdk / "SDKSettings.json").read_text())
    system = sdk / "usr/lib/libSystem.tbd"
    frameworks = sdk / "System/Library/Frameworks"
    layout = {f: str((frameworks / (f + ".framework") / (f + ".tbd")).resolve(strict=True)
                     .relative_to(frameworks)) for f in [*FRAMEWORKS, "Accelerate", "OpenGL"]}
    info = dict(selection="external" if external else "bundled", version=settings["Version"],
                os=run("/usr/bin/sw_vers", "-productVersion", cwd=root, env=env),
                clang=run(cc, "--version", cwd=root, env=env).splitlines()[0],
                target=run(cc, "-dumpmachine", cwd=root, env=env),
                system_documents=system.read_bytes().count(b"--- !tapi-tbd"),
                system_sha256=digest(system), system_path=str(system.resolve().relative_to(sdk)),
                framework_paths=layout)
    return cc, sdk, info


def mac_image(image, mode, mixed, umbrella, info, env, vector):
    """Inspect actual chained bindings. Deferred dylibs are patched after ld runs."""
    data = image.read_bytes()
    if struct.unpack_from("<II", data) != (0xfeedfacf, 0x0100000c):
        raise RuntimeError("Expected an arm64 Mach-O image")
    position, fixups, version = 32, None, None
    dependencies = []
    for _ in range(struct.unpack_from("<I", data, 16)[0]):
        kind, length, offset = struct.unpack_from("<III", data, position)
        if kind == 0xc:  # LC_LOAD_DYLIB
            end = data.index(0, position + offset, position + length)
            dependencies.append(data[position + offset:end].decode())
        elif kind == 0x80000034:  # LC_DYLD_CHAINED_FIXUPS
            fixups = offset
        elif kind == 0x32 and offset == 1:  # LC_BUILD_VERSION, macOS
            version = struct.unpack_from("<II", data, position + 12)
        position += length
    if version is None or fixups is None:
        raise RuntimeError("Widget image lacks macOS build version or chained fixups")

    def unpack_version(number):
        return f"{number >> 16}.{(number >> 8) & 255}" + (f".{number & 255}" if number & 255 else "")

    minimum, sdk = map(unpack_version, version)
    if sdk != info["version"] or info.setdefault("deployment_minimum", minimum) != minimum:
        raise RuntimeError(("inconsistent SDK or deployment target", sdk, minimum, info))
    imports, strings, count, fmt, encoding = struct.unpack_from("<IIIII", data, fixups + 8)
    if fmt != 1 or encoding:
        raise RuntimeError("Unexpected chained import encoding")
    actual = {}
    for i in range(count):
        entry = struct.unpack_from("<I", data, fixups + imports + 4 * i)[0]
        start = fixups + strings + (entry >> 9)
        symbol = data[start:data.index(0, start)].decode()
        if symbol in ("_CGContextFillRect", "_CFStringGetTypeID", "_simple_add", "_vDSP_vadd"):
            ordinal = entry & 0x1ff
            if not 1 <= ordinal <= len(dependencies):
                raise RuntimeError(("unbound or weak import", symbol, ordinal))
            actual[symbol] = Path(dependencies[ordinal - 1]).name
    expected = {"_CGContextFillRect": "AppKit" if umbrella else "CoreGraphics",
                "_CFStringGetTypeID": "AppKit" if umbrella else "CoreFoundation"}
    if vector:
        expected["_vDSP_vadd"] = "Accelerate"
    vendor = "@loader_path/libadder.dylib"
    if mixed:
        expected["_simple_add"] = "libadder.dylib"
    if actual != expected or (vendor in dependencies) != mixed:
        raise RuntimeError(("unexpected widget providers", expected, actual, dependencies))
    if mode == "debug":
        output = run("/usr/bin/xcrun", "dwarfdump", "--uuid", image, str(image) + ".dSYM",
                     cwd=image.parent, env=env)
        ids = re.findall(r"UUID: ([\da-fA-F-]+) \(arm64\)", output)
        if len(ids) != 2 or ids[0] != ids[1]:
            raise RuntimeError(("mismatched debug symbols", output))
        actual["dsym_uuid"] = ids[0]
    return actual


def check_sdk_errors(compiler, root, sdk, app, manifest, valid, env, stage):
    """Keep Clang's headers intact while giving the driver a private stub tree."""
    wrapper = root / "external/llvm/bin/clang"
    wrapper.parent.mkdir(parents=True)
    put(wrapper, '#!/bin/sh\nexport SDKROOT="$MEO_TEST_HEADERS"\nexec /usr/bin/clang "$@"\n')
    wrapper.chmod(0o755)
    shadow = root / "bad SDK"
    system = shadow / "usr/lib/libSystem.tbd"
    system.parent.mkdir(parents=True)
    run_env = dict(env, MEO_CLANG=str(wrapper), MEO_TEST_HEADERS=str(sdk), SDKROOT=str(shadow))
    prior = published(app)

    def reject(*markers):
        result = subprocess.run([compiler, "build"], cwd=app, env=run_env, timeout=120,
                                text=True, capture_output=True)
        if (result.returncode != 1 or result.stdout or not prior or prior != published(app)
                or any(stage.iterdir()) or any(m not in result.stderr for m in
                    (*markers, "previous executable preserved", str(shadow)))):
            raise RuntimeError((markers, result))

    # A malformed alias must not be retried via the valid versioned stub.
    shutil.copyfile(sdk / "usr/lib/libSystem.tbd", system.with_name("libSystem.B.tbd"))
    put(system, "bad metadata\n")
    reject("addapp/meo.toml", str(system))
    system.unlink()

    def name(f):
        return f"/System/Library/Frameworks/{f}.framework/Versions/A/{f}"

    def stub(f, child=None, target="arm64-macos", version=4):
        path = shadow / (name(f)[1:] + ".tbd")
        path.parent.mkdir(parents=True, exist_ok=True)
        group = f"  - targets: [ {target} ]\n"
        edge = f"reexported-libraries:\n{group}    libraries: [ '{name(child)}' ]\n" if child else ""
        put(path, f"--- !tapi-tbd\ntbd-version: {version}\ntargets: [ {target} ]\ninstall-name: '{name(f)}'\n"
            f"{edge}exports:\n{group}    symbols: [ _sample ]\n...\n")

    stub("Panel", "Middle")
    stub("Middle", "Leaf")
    broken = valid.replace(json.dumps(FRAMEWORKS), '[\n    "Panel"\n]')
    line = next(i for i, text in enumerate(broken.splitlines(), 1) if '"Panel"' in text)
    chain = " required by ".join(name(f) for f in ("Leaf", "Middle", "Panel"))
    markers = (f"palette/meo.toml:{line}:", name("Leaf") + ".tbd", chain)
    put(manifest, broken)
    try:
        reject(*markers, "missing, ambiguous or unsafe SDK stub")
        stub("Leaf", target="x86_64-macos")
        reject(*markers, "no compatible arm64 macOS target")
        stub("Leaf", version=99)
        reject(*markers, "invalid or unsupported TAPI v4 metadata")
    finally:
        put(manifest, valid)

    # The llvm/bin/clang suffix alone must not select the bundled SDK.
    run_env["SDKROOT"] = str(sdk)
    if run(compiler, "run", cwd=app, env=run_env) != "5" or any(stage.iterdir()):
        raise RuntimeError("External SDK repair failed")
    print("PASS SDK diagnostics, 4 preserved builds and external llvm/bin/clang repair", flush=True)
    return ["malformed libSystem alias", "missing child", "wrong target", "unknown TAPI version"]


def exercise(compiler, root):
    stage = root / "staging"
    stage.mkdir()
    env = dict(os.environ, TMPDIR=str(stage), TEMP=str(stage), TMP=str(stage))
    env.pop("MEO_TRACE_NATIVE_BYTES", None)
    if MAC:
        cc, sdk, info = mac_sdk(root, compiler, env)
        # example(..., "shared") always uses bundled Clang. Build the vendor
        # dylib with the same SDK as the archive and the consuming project.
        app, pkg = project_files(compiler, root / "project", "unit", True, env)
        shared = pkg / "libadder.dylib"
        run(cc, "-dynamiclib", "-install_name", "@loader_path/" + shared.name,
            "add.c", "-o", shared, cwd=pkg, env=env)
    else:
        env.pop("MEO_CLANG", None)
        cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
        app, pkg = example(compiler, root / "project", "shared")
        shared = next(pkg.glob("adder.dll" if WINDOWS else "libadder.*"))
    flags = (["--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(compiler.parent / "mingw")] if WINDOWS else ["-fPIC"])
    put(pkg / "draw.c", DRAW)
    run(cc, *flags, "-std=c99", "-c", "draw.c", "-o", "draw.o", cwd=pkg, env=env)
    archive = pkg / "widget.a"
    if MAC:
        run("/usr/bin/ar", "rcs", archive, "draw.o", cwd=pkg, env=env)
    else:
        archive.write_bytes(indexed_archive([(pkg / "draw.o").read_bytes()], [(b"draw_button", 0)]))

    # The archive and the framework settings belong to distinct dependencies.
    palette = package(app.parent, "palette", 'extern "C" c_int widget_ready(); '
                      'public int64 ready() { unsafe { return widget_ready(); } }')
    put(palette / "ready.h", "int widget_ready(void);\n")
    put(palette / "ready.c", READY)
    manifest = palette / "meo.toml"
    valid = (manifest.read_text() + '[native]\nsource="ready.h"\nunits=["ready.c"]\n'
             f'[native.platform.macos]\nframeworks={json.dumps(FRAMEWORKS)}\n')
    put(manifest, valid)
    with (app / "meo.toml").open("a") as out:
        out.write('palette={path="../palette"}\n')
    put(app / "src/addapp/main.meo", "module addapp; import std.console { print }; "
        "import adder; import palette; void main() { print(adder.sum() + palette.ready()); }\n")
    bridge = package(app.parent, "bridge", 'import adder; import palette; '
                     'export "C" int64 total() { return adder.sum() + palette.ready(); }',
                     ["adder", "palette"])

    def configure(mixed):
        libraries = [archive.name] + ([shared.name] if mixed else [])
        put(pkg / "meo.toml", '[package]\nname="adder"\nkind="library"\n'
            f'[native]\nheaders=["widget.h"]\nlibraries={json.dumps(libraries)}\n')
        put(pkg / "widget.h", "int draw_button(void);\n" + ("int simple_add(int,int);\n" if mixed else ""))
        call = "simple_add(draw_button(), 2)" if mixed else "draw_button()"
        put(pkg / "src/adder/main.meo", 'module adder;\nextern "C" c_int draw_button();\n'
            + (EXTERN if mixed else "") + "public int64 sum() { unsafe { return " + call + "; } }\n")

    configure(False)
    # Analysis must succeed without Clang, even with an absent SDK framework.
    isolated = root / "analysis"
    isolated.mkdir()
    exe = Path(shutil.copy2(compiler, isolated))
    shutil.copytree(compiler.parent / "stdlib", isolated / "stdlib")
    quiet = dict(env, PATH=str(isolated / "empty"))
    quiet.pop("MEO_CLANG", None)
    quiet.pop("SDKROOT", None)
    absent = valid.replace('"CoreGraphics"', '\n  "' + MISSING + '"')
    put(manifest, absent)
    before = _snapshot(app.parent)
    if (run(exe, "check", cwd=app, env=quiet) or open_diagnostics(exe, app, quiet) or
            before != _snapshot(app.parent)):
        raise RuntimeError("framework analysis changed the project or reported diagnostics")
    put(manifest, valid)
    report = dict(platform=sys.platform, compiler=digest(compiler), archive=digest(archive),
                  frameworks=FRAMEWORKS, renderer="CoreGraphics" if MAC else "software",
                  red_pixels=4, checked_bytes=64, analysis_without_clang=True,
                  declared_missing_framework="rejected" if MAC else "ignored", modes={})
    if MAC:
        report["native_pairs_per_call"] = dict(color_spaces=3, contexts=2)
        report["sdk"] = info
        report["bindings"] = {}

    def build(mode, mixed=False, umbrella=False, vector=False):
        library = mode == "library"
        flags = ["--debug"] if mode == "debug" else []
        product = Path(run(compiler, "build", *flags, cwd=bridge if library else app, env=env))
        runtime = dict(env)
        expected = 7 if mixed else 5
        if mixed:
            directory = product if library else product.parent
            shutil.copy2(shared, directory)
            if sys.platform == "linux":
                runtime["LD_LIBRARY_PATH"] = str(directory)
        image = product
        if library:
            image, _ = consume(root, compiler, cc, product, expected=expected)
        elif (run(product, cwd=root, env=runtime) != str(expected) or
              (mode == "release" and run(compiler, "run", cwd=app, env=runtime) != str(expected))):
            raise RuntimeError(("unexpected widget result", mode, mixed))
        if MAC:
            key = ("vector" if vector else "umbrella" if umbrella else "mixed" if mixed else "direct")
            report["bindings"][key + "_" + mode] = mac_image(image, mode, mixed, umbrella, info, env, vector)
        if any(stage.iterdir()):
            raise RuntimeError(list(stage.iterdir()))
        return expected

    for mode in ("release", "debug", "library"):
        where = bridge if mode == "library" else app
        output = build(mode)
        saved = published(where)
        if not saved or (mode == "debug" and "debug/addapp.meodbg.json" not in saved):
            raise RuntimeError(("missing publication", mode, saved))
        put(manifest, absent)
        try:
            if MAC:
                paths = set(root.rglob("*"))
                flags = ["--debug"] if mode == "debug" else []
                rejected = subprocess.run([compiler, "build", *flags], cwd=where, env=env,
                                          timeout=120, text=True, capture_output=True)
                preserved = "previous bundles preserved" if mode == "library" else "previous executable preserved"
                line = next(i for i, text in enumerate(absent.splitlines(), 1) if MISSING in text)
                if (rejected.returncode != 1 or rejected.stdout or MISSING not in rejected.stderr
                        or f"palette/meo.toml:{line}" not in rejected.stderr or str(sdk) not in rejected.stderr
                        or preserved not in rejected.stderr or published(where) != saved
                        or paths != set(root.rglob("*")) or any(stage.iterdir())):
                    raise RuntimeError((mode, rejected, list(stage.iterdir())))
            elif mode == "release":
                build(mode)
        finally:
            put(manifest, valid)
        if MAC:
            build(mode)
        report["modes"][mode] = dict(output=output, artifacts=saved)
        print("PASS offscreen widget", mode, report["renderer"], flush=True)
    if MAC and info["selection"] == "external":
        report["rejected_sdk_inputs"] = check_sdk_errors(compiler, root, sdk, app, manifest, valid, env, stage)
    configure(True)
    for mode in (("release", "debug", "library") if MAC else ("release", "debug")):
        report["modes"][mode]["mixed_output"] = build(mode, mixed=True)
        print("PASS widget with archive and shared provider", mode, flush=True)
    if MAC:
        # Resolve CFStringGetTypeID through AppKit -> Foundation -> CoreFoundation.
        put(manifest, valid.replace(json.dumps(FRAMEWORKS), json.dumps(["AppKit"])))
        for mode in ("release", "debug", "library"):
            report["modes"][mode]["umbrella_output"] = build(mode, mixed=True, umbrella=True)
        report["umbrella_only_output"] = report["modes"]["release"]["umbrella_output"]
        print("PASS widget and CFStringGetTypeID via AppKit reexports", flush=True)
        # Accelerate -> vecLib -> embedded libvDSP.dylib. Use caller-owned
        # stack buffers and verify both the answer and the import ordinal.
        put(manifest, valid.replace(json.dumps(FRAMEWORKS), json.dumps([*FRAMEWORKS, "Accelerate"])))
        put(palette / "ready.c", """#include <Accelerate/Accelerate.h>
#include <CoreFoundation/CFString.h>
int widget_ready(void) {
    float x[] = {1, 2}, y[] = {3, 4}, result[] = {0, 0};
    vDSP_vadd(x, 1, y, 1, result, 1, 2);
    return CFStringGetTypeID() && result[0] == 4 && result[1] == 6;
}
""")
        report["vector_output"] = build("release", mixed=True, vector=True)
        print("PASS widget with Accelerate nested dylib", flush=True)
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo framework ") as folder:
        result = exercise(args.compiler.resolve(strict=True), Path(folder).resolve())
    if args.report:
        args.report.write_text(json.dumps(result, indent=2) + "\n", encoding="utf8")
