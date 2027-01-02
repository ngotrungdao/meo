"""Exercise a staged desktop SDL package, using only the dummy video backend by default."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[4]))
from tests import TESTS

from tests.support.compiler import toolchain
import argparse
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
FIX = ROOT / "meow/tests/integration/graphics/sdl"
WINDOWS = os.name == "nt"
APPLE = sys.platform == "darwin"
LIB = "SDL3.dll" if WINDOWS else "libSDL3.0.dylib" if APPLE else "libSDL3.so.0"


def run(cwd, *args, env=None, failure=False):
    p = subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
    if bool(p.returncode) != failure:
        raise RuntimeError(f"{args}: {p.returncode}\n{p.stdout}\n{p.stderr[:2600]}")
    return p.stderr if failure else p.stdout.strip()


def deploy(folder, lib):
    folder.mkdir(parents=True, exist_ok=True)
    shutil.copy2(lib, folder / lib.name)
    if APPLE:
        shutil.copy2(lib.with_name("libmeosdl.dylib"), folder / "libmeosdl.dylib")


def build_tracked(compiler, work, pkg, lib, source, header, *units):
    """Build only the diagnostic copy with the Meo and SDL allocation ledgers."""
    run(work, compiler, "--emit-c", "--c-header", header, source, work / "program.c")
    exe = work / ("tracked" + compiler.suffix)
    run(work, *toolchain(compiler), "-I", pkg / "native", "-I", pkg / "sdk/include",
        "-I", work, "-I", compiler.parent / "stdlib",
        "-DMSDL_TRACK_PROJECT", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
        "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE",
        TESTS / "memory/allocations/providers/allocation_probe.c", FIX / "lifetime.c", *units, lib, "-o", exe)
    return exe


def ledger(compiler, work, pkg, lib, env):
    cc = toolchain(compiler)
    includes = ["-I", pkg / "native", "-I", pkg / "sdk/include"]
    deploy(work, lib)
    lifetime = work / ("lifetime" + compiler.suffix)
    run(work, *cc, *includes, FIX / "lifetime.c", lib, "-o", lifetime)
    result = run(work, lifetime, env=env)
    if result != "PASS native final 0, SDL final 0 blocks and bytes":
        raise RuntimeError(result)
    print(result, flush=True)
    # Exercise exactly the wrapper used by the app under the allocation probe.
    # The extra C hook verifies the SDL side even on fatal Meo allocation exits.
    api = (pkg / "src/sdl/api.meo").read_text(encoding="utf8").removeprefix("module sdl;")
    source = work / "lifetime.meo"
    source.write_text(api + """
extern "C" void msdl_track();
extern "C" void msdl_no_textures();
extern "C" void msdl_trace(int64 firstValue, int64 secondValue);
extern "C" void msdl_reset(int64 idValue);
extern "C" void msdl_retry();
exception Interrupted {}
void scoped() {
    own Window ownerData = new Window("Méo", 32, 32, true);
    own Window firstOwner = new Window("first", 32, 32, true);
    own NativeBuffer bytesOwner = new NativeBuffer(32);
    weak NativeBuffer bytesView = bytesOwner;
    ownerData.textInput(true);
    ownerData.setClipboardText("Méo");
    if (ownerData.clipboardText(bytesView) != "Méo") { throw SdlError("clipboard", "mismatch"); }
    int64 idValue = ownerData.id();
    own NativeBuffer pixels = new NativeBuffer(8);
    weak NativeBuffer pixelsView = pixels;
    pixels[0] = 255;
    pixels[3] = 255;
    int64 original = 0;
    try { original = ownerData.createTexture(TextureFormat.Rgba8, 1, 1, pixelsView, 4); }
    catch (OutOfMemoryException oom) {
        unsafe { msdl_no_textures(); }
        rethrow;
    }
    int64 secondValue = ownerData.createTexture(TextureFormat.Rgba8, 1, 1, pixelsView, 4);
    ownerData.destroyTexture(original);
    ownerData.updateTexture(secondValue, pixelsView, 8);
    ownerData.drawTexture(secondValue, 1, 1);
    unsafe { msdl_reset(idValue); }
    own Event reset = new Event();
    weak Event resetView = &reset;
    if (!firstOwner.nextEvent(10, bytesView, resetView)) { throw SdlError("events", "missing reset"); }
    if (reset.kindValue != EventKind.RenderReset || reset.windowId != idValue) {
        throw SdlError("reset", "wrong window");
    }
    try {
        ownerData.recreateRenderer();
        throw SdlError("unexpected", "recreation succeeded");
    } catch (SdlError failedValue) {
        if (failedValue.operationValue != "recreateRenderer" || failedValue.detail != "denied renderer") { throw failedValue; }
    }
    try {
        ownerData.drawTexture(secondValue, 0, 0);
        throw SdlError("unexpected", "stale texture");
    } catch (SdlError stale) {
        if (stale.operationValue != "texture") { throw stale; }
    }
    unsafe { msdl_retry(); }
    ownerData.recreateRenderer();
    int64 replacement = ownerData.createTexture(TextureFormat.Rgba8, 1, 1, pixelsView, 4);
    ownerData.clear(0);
    ownerData.drawTexture(replacement, 2, 2);
    if (ownerData.pixel(2, 2) != 16711680) { throw SdlError("reset", "missing pixel"); }
    ownerData.present();
    unsafe { msdl_trace(firstOwner.id(), idValue); }
    own Event closeOwner = new Event();
    weak Event close = &closeOwner;
    if (!ownerData.nextEvent(10, bytesView, close)) { throw SdlError("events", "missing close"); }
    if (closeOwner.kindValue != EventKind.Close || closeOwner.windowId != firstOwner.id()) {
        throw SdlError("close", "wrong window");
    }
    firstOwner.close();
    own Event keyOwner = new Event();
    weak Event keyView = &keyOwner;
    if (!ownerData.nextEvent(0, bytesView, keyView)) { throw SdlError("events", "missing key"); }
    own Event editOwner = new Event();
    weak Event editView = &editOwner;
    if (!ownerData.nextEvent(0, bytesView, editView)) { throw SdlError("events", "missing edit"); }
    own Event commit = new Event();
    weak Event commitView = &commit;
    if (!ownerData.nextEvent(0, bytesView, commitView)) { throw SdlError("events", "missing commit"); }
    if (keyOwner.kindValue != EventKind.KeyDown || keyOwner.windowId != idValue || !keyOwner.repeatValue ||
        keyOwner.timestampNs != 101 || editOwner.kindValue != EventKind.Edit || editOwner.startValue != 1 ||
        editOwner.textValue2 != "Méo" || commit.kindValue != EventKind.Text || commit.textValue2 != "世界") {
        throw SdlError("events", "copy or dispatch mismatch");
    }
    ownerData.clear(42);
    if (ownerData.pixel(1, 1) != 42) { throw SdlError("pixel", "mismatch"); }
    try { ownerData.clear(-1); } catch (SdlError errorValue) {
        if (errorValue.detail == "") { throw errorValue; }
    }
    throw Interrupted();
}
void main() {
    unsafe { msdl_track(); }
    try { scoped(); } catch (Interrupted done) {}
}
""", encoding="utf8")
    header = work / "test.h"
    header.write_text((pkg / "native/bridge.h").read_text() + "\nint SDL_GetVersion(void);\n"
                      "void msdl_track(void);\nvoid msdl_trace(int64_t, int64_t);\n"
                      "void msdl_reset(int64_t);\nvoid msdl_retry(void);\n"
                      "void msdl_no_textures(void);\n", encoding="utf8")
    exe = build_tracked(compiler, work, pkg, lib, source, header)

    def probe(*args):
        p = subprocess.run([exe, *args], cwd=work, env=env, text=True, capture_output=True, timeout=20)
        if (p.returncode not in (0, 1) or (not args and p.returncode) or
                (p.returncode and not re.search(
                    r"^MEO .*?(allocation failed|weak handle acquisition failed|exception storage failed|OutOfMemoryException)",
                    p.stderr, re.M)) or
                "native final 0" not in p.stderr or not re.search(r"peak \d+ final 0", p.stderr)
                or "Sanitizer" in p.stderr or "runtime error:" in p.stderr):
            raise RuntimeError((args, p.returncode, p.stderr))
        return p
    good = probe("count")
    if good.returncode:
        raise RuntimeError(good.stderr)
    attempts = int(re.search(r"allocation attempts (\d+)", good.stderr)[1])
    if not 1 <= attempts <= 200:
        raise RuntimeError(good.stderr)
    for n in range(1, attempts + 1):
        for mode in ("once", "repeat"):
            probe(str(n), mode)
    probe()
    print("PASS", attempts * 2, "injected allocation cases, zero final bytes and native handles", flush=True)


def test(compiler, package, work, desktop):
    env = dict(os.environ, SDL_VIDEO_DRIVER="dummy")
    run(work, compiler, "create", "cli", "scene")
    app = work / "scene"
    source = app / "src/scene/main.meo"
    source.write_text('module scene; import std.console { print }; void main() { print("control"); }')
    run(app, compiler, "build")
    if run(app, compiler, "run") != "control":
        raise RuntimeError("independent CLI control failed")
    pkg = work / "sdl"
    shutil.copytree(package, pkg)
    lib = pkg / "sdk" / LIB
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[dependencies]\nsdl = { path = "../sdl" }\n')
    shutil.copyfile(FIX / "windows.meo", source)
    run(app, compiler, "build")
    exe = app / "build" / ("scene" + compiler.suffix)
    deploy(exe.parent, lib)
    if sys.platform == "linux":
        env["LD_LIBRARY_PATH"] = str(lib.parent)
    if run(app, compiler, "run", env=env) != "scene OK":
        raise RuntimeError("scene output")
    run(app, compiler, "build", "--debug")
    deploy(exe.parent / "debug", lib)
    if run(app, exe.parent / "debug" / exe.name, env=env) != "scene OK":
        raise RuntimeError("debug scene output")
    print("PASS CLI control, release/debug, clipping, texture lifetime, renderer recreation and restart", flush=True)
    saved = exe.read_bytes()
    entries = set(exe.parent.iterdir())
    backup = pkg / "backup"
    lib.rename(backup)
    try:
        error = run(app, compiler, "build", failure=True)
        if LIB not in error or exe.read_bytes() != saved or set(exe.parent.iterdir()) != entries:
            raise RuntimeError(error)
        # Wrong machine in a disposable copy of the actual library. Keep
        # the stamped package and the successful runtime copy unchanged.
        image = bytearray(backup.read_bytes())
        if WINDOWS:
            pe = struct.unpack_from("<I", image, 60)[0]
            struct.pack_into("<H", image, pe + 4, 0xaa64)
        elif APPLE:
            struct.pack_into("<I", image, 4, 0x01000007)
        else:
            struct.pack_into("<H", image, 18, 183)
        lib.write_bytes(image)
        error = run(app, compiler, "build", failure=True)
        if (LIB not in error or exe.read_bytes() != saved or
                set(exe.parent.iterdir()) != entries):
            raise RuntimeError(error)
    finally:
        backup.replace(lib)
    if run(app, exe, env=env) != "scene OK":
        raise RuntimeError("damaged previous executable")
    print("PASS missing and incompatible library rejection, rollback and staging cleanup", flush=True)
    ledger(compiler, work, pkg, lib, env)
    drivers = ["dummy"]
    if desktop:
        drivers.append("windows" if WINDOWS else "cocoa" if APPLE else "x11")
    for driver in drivers:
        virtual = "true" if driver == "dummy" else "false"
        minimize = "true" if driver == "windows" else "false"
        source.write_text((FIX / "display.meo").read_text(encoding="utf8") +
                          f"\nbool virtualDesktop() {{ return {virtual}; }}\n"
                          f"bool testMinimize() {{ return {minimize}; }}\n", encoding="utf8")
        run(app, compiler, "build")
        output = run(app, compiler, "run", env=dict(env, SDL_VIDEO_DRIVER=driver))
        if not re.fullmatch(r"displays [1-9]\d*\s*display OK", output):
            raise RuntimeError(output)
        print("PASS", driver, "resize, scaled pixels, texture recovery, present and close,", output, flush=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler", type=Path, required=True)
    p.add_argument("--package", type=Path, required=True)
    p.add_argument("--desktop", action="store_true", help="also show a bounded native resize test")
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="sdl test ") as tmp:
        test(args.compiler.resolve(), args.package.resolve(), Path(tmp).resolve(), args.desktop)


if __name__ == "__main__":
    main()
