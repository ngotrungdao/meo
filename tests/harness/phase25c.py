"""Exercise a staged desktop SDL package, using only the dummy video backend by default."""
import argparse
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIX = ROOT / "tests/fixtures/phase25c"
WINDOWS = os.name == "nt"
APPLE = sys.platform == "darwin"
LIB = "SDL3.dll" if WINDOWS else "libSDL3.0.dylib" if APPLE else "libSDL3.so.0"


def run(cwd, *args, env=None, failure=False):
    p = subprocess.run(args, cwd=cwd, env=env, capture_output=True, text=True, timeout=150)
    if bool(p.returncode) != failure:
        raise RuntimeError(f"{args}: {p.returncode}\n{p.stdout}\n{p.stderr[:2600]}")
    return p.stderr if failure else p.stdout.strip()


def toolchain(compiler):
    if not WINDOWS:
        return ["/usr/bin/clang", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    cc = compiler.parent / "llvm/bin/clang.exe"
    return [cc, "--no-default-config", "--target=x86_64-w64-windows-gnu",
            "--sysroot=" + str(compiler.parent / "mingw"),
            "--ld-path=" + str(cc.with_name("ld.lld.exe")), "-rtlib=libgcc", "-static"]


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
        FIX.parent / "allocation_probe.c", FIX / "lifetime.c", *units, lib, "-o", exe)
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
extern "C" void msdl_trace(int64 v_first, int64 v_second);
extern "C" void msdl_reset(int64 v_id);
extern "C" void msdl_retry();
exception Interrupted {}
void scoped() {
    Window s_owner = new Window("Méo", 32, 32, true);
    Window s_first = new Window("first", 32, 32, true);
    NativeBuffer s_bytes = new NativeBuffer(32);
    NativeBuffer w_bytes = s_bytes;
    s_owner.textInput(true);
    s_owner.setClipboardText("Méo");
    if (s_owner.clipboardText(w_bytes) != "Méo") { throw SdlError("clipboard", "mismatch"); }
    int64 v_id = s_owner.id();
    NativeBuffer s_pixels = new NativeBuffer(8);
    NativeBuffer w_pixels = s_pixels;
    s_pixels[0] = 255;
    s_pixels[3] = 255;
    int64 v_original = 0;
    try { v_original = s_owner.createTexture(TextureFormat.Rgba8, 1, 1, w_pixels, 4); }
    catch (OutOfMemoryException v_oom) {
        unsafe { msdl_no_textures(); }
        rethrow;
    }
    int64 v_second = s_owner.createTexture(TextureFormat.Rgba8, 1, 1, w_pixels, 4);
    s_owner.destroyTexture(v_original);
    s_owner.updateTexture(v_second, w_pixels, 8);
    s_owner.drawTexture(v_second, 1, 1);
    unsafe { msdl_reset(v_id); }
    Event s_reset = new Event();
    Event w_reset = s_reset;
    if (!s_first.nextEvent(10, w_bytes, w_reset)) { throw SdlError("events", "missing reset"); }
    if (s_reset.v_kind != EventKind.RenderReset || s_reset.v_windowId != v_id) {
        throw SdlError("reset", "wrong window");
    }
    try {
        s_owner.recreateRenderer();
        throw SdlError("unexpected", "recreation succeeded");
    } catch (SdlError v_failed) {
        if (v_failed.v_operation != "recreateRenderer" || v_failed.v_detail != "denied renderer") { throw v_failed; }
    }
    try {
        s_owner.drawTexture(v_second, 0, 0);
        throw SdlError("unexpected", "stale texture");
    } catch (SdlError v_stale) {
        if (v_stale.v_operation != "texture") { throw v_stale; }
    }
    unsafe { msdl_retry(); }
    s_owner.recreateRenderer();
    int64 v_replacement = s_owner.createTexture(TextureFormat.Rgba8, 1, 1, w_pixels, 4);
    s_owner.clear(0);
    s_owner.drawTexture(v_replacement, 2, 2);
    if (s_owner.pixel(2, 2) != 16711680) { throw SdlError("reset", "missing pixel"); }
    s_owner.present();
    unsafe { msdl_trace(s_first.id(), v_id); }
    Event s_close = new Event();
    Event w_close = s_close;
    if (!s_owner.nextEvent(10, w_bytes, w_close)) { throw SdlError("events", "missing close"); }
    if (s_close.v_kind != EventKind.Close || s_close.v_windowId != s_first.id()) {
        throw SdlError("close", "wrong window");
    }
    s_first.close();
    Event s_key = new Event();
    Event w_key = s_key;
    if (!s_owner.nextEvent(0, w_bytes, w_key)) { throw SdlError("events", "missing key"); }
    Event s_edit = new Event();
    Event w_edit = s_edit;
    if (!s_owner.nextEvent(0, w_bytes, w_edit)) { throw SdlError("events", "missing edit"); }
    Event s_commit = new Event();
    Event w_commit = s_commit;
    if (!s_owner.nextEvent(0, w_bytes, w_commit)) { throw SdlError("events", "missing commit"); }
    if (s_key.v_kind != EventKind.KeyDown || s_key.v_windowId != v_id || !s_key.v_repeat ||
        s_key.v_timestampNs != 101 || s_edit.v_kind != EventKind.Edit || s_edit.v_start != 1 ||
        s_edit.v_text != "Méo" || s_commit.v_kind != EventKind.Text || s_commit.v_text != "世界") {
        throw SdlError("events", "copy or dispatch mismatch");
    }
    s_owner.clear(42);
    if (s_owner.pixel(1, 1) != 42) { throw SdlError("pixel", "mismatch"); }
    try { s_owner.clear(-1); } catch (SdlError v_error) {
        if (v_error.v_detail == "") { throw v_error; }
    }
    throw Interrupted();
}
void main() {
    unsafe { msdl_track(); }
    try { scoped(); } catch (Interrupted v_done) {}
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
