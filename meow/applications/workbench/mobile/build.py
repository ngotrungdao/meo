"""Build the shared Workbench with SDL's mobile entry points in a fresh output tree."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[3]
SDL = "SDL3-3.4.22"
PIN = "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427"
FEATURES = ["NK_INCLUDE_FIXED_TYPES=1", "NK_INCLUDE_VERTEX_BUFFER_OUTPUT=1", "NK_UINT_DRAW_INDEX=1"]


def run(*args, **kw):
    subprocess.run(args, check=True, **kw)


def extract(cache):
    archive = cache / (SDL + ".tar.gz")
    if hashlib.sha256(archive.read_bytes()).hexdigest() != PIN:
        raise ValueError("SDL source checksum mismatch")
    source = cache / SDL
    if not source.exists():
        with tarfile.open(archive, "r:gz") as tar:
            tar.extractall(cache, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    return source


def prepare(work, args):
    ui = work / "nuklear"
    run(sys.executable, "-B", ROOT / "meow/packages/nuklear/prepare.py",
        "--compiler", args.compiler, args.header, ui)
    src = work / "src"
    shutil.copytree(ui / "src", src)
    for name in ("sdl", "nuklear_sdl"):
        shutil.copytree(ROOT / "meow/packages" / name / "src" / name, src / name)
    app = src / "workbench"
    app.mkdir()
    shutil.copyfile(HERE.parent / "src/workbench/view.meo", app / "view.meo")
    shutil.copyfile(HERE / "host.meo", app / "host.meo")
    native = ROOT / "meow/packages/sdl/native"
    headers = [native / "bridge.h", native / "version.h", ui / "native/ui.h"]
    (work / "combined.h").write_text("\n".join(p.read_text() for p in headers)
        + "\nvoid wb_observe(int64_t,int64_t,int64_t,int64_t,int64_t);\n"
          "int64_t wb_restart(int64_t);\n")
    assets = work / "assets"
    assets.mkdir()
    shutil.copyfile(ROOT / "LICENSE", assets / "Meo-LICENSE.txt")
    shutil.copyfile(args.source / "LICENSE.txt", assets / "SDL-LICENSE.txt")
    shutil.copyfile(args.header, assets / "nuklear.h")


def emit(args, work, target, compiler, sdk=None):
    out = work / target
    out.mkdir()
    env = dict(os.environ, MEO_CLANG=str(compiler))
    if sdk:
        env["MEO_IOS_SIMULATOR_SDK"] = sdk
    app = work / "src/workbench"
    # The Mac emitter accepts standalone C only. The simulator SDK, target
    # and deployment floor apply when compiling that unit in CMake.
    selection = [] if sdk else ["--target", target]
    run(args.compiler, *selection, "--emit-c", "--c-header", work / "combined.h",
        app / "host.meo", app / "view.meo", out / "program.c", env=env, cwd=work)
    return out


def android(args, work):
    tools = args.ndk / "toolchains/llvm/prebuilt/linux-x86_64/bin"
    for abi, arch, target in (("x86_64", "x86_64", "android-x86_64"),
                              ("arm64-v8a", "aarch64", "android-arm64")):
        objects = args.cache / abi
        if not (objects / "CMakeCache.txt").exists():
            disabled = "TEST_LIBRARY TESTS EXAMPLES AUDIO CAMERA HAPTIC JOYSTICK SENSOR HIDAPI GPU DIALOG"
            run("cmake", "-S", args.source, "-B", objects, "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_TOOLCHAIN_FILE=" + str(args.ndk / "build/cmake/android.toolchain.cmake"),
                "-DANDROID_ABI=" + abi, "-DANDROID_PLATFORM=android-35", "-DSDL_STATIC=OFF",
                "-DSDL_SHARED=ON", *["-DSDL_" + name + "=OFF" for name in disabled.split()])
        run("cmake", "--build", objects, "--target", "SDL3-shared")
        clang = tools / (arch + "-linux-android35-clang")
        unit = emit(args, work, target, clang)
        folder = work / "jniLibs" / abi
        folder.mkdir(parents=True)
        shutil.copyfile(objects / "libSDL3.so", folder / "libSDL3.so")
        includes = [unit, work / "nuklear/native", ROOT / "meow/packages/sdl/native",
                    args.compiler.parent / "stdlib", args.source / "include", ROOT / "tests/integration/mobile/providers"]
        run(clang, "-std=gnu11", "-shared", "-fPIC", "-Wl,--no-undefined", "-Wl,-soname,libmain.so",
            *["-D" + f for f in FEATURES], *(["-DWB_CHECKS"] if args.checks else []),
            *["-I" + str(p) for p in includes],
            *[HERE / file for file in ("entry.c", "program_host.c", "sdl_owner.c", "ui_owner.c")],
            "-L", folder, "-lSDL3", "-llog", "-lm", "-o", folder / "libmain.so")
        for lib in folder.glob("*.so"):
            run(tools / "llvm-strip", "--strip-unneeded", lib)
        symbols = subprocess.check_output([tools / "llvm-nm", "-D", folder / "libmain.so"], text=True)
        if "SDL_main" not in symbols.split():
            raise RuntimeError("missing SDL main entry")
        print("PASS linked", abi, flush=True)
    shutil.copytree(args.source / "android-project/app/src/main/java", work / "java")
    if args.checks:
        (work / "assets/workbench-checks").touch()


def ios(args, work):
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphonesimulator", "--show-sdk-path"],
                                  text=True).strip()
    unit = emit(args, work, "ios-arm64-simulator", "/usr/bin/clang", sdk)
    build = args.cache / "ios-build"
    run("cmake", "-S", HERE, "-B", build, "-DCMAKE_SYSTEM_NAME=iOS",
        "-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_SYSROOT=" + sdk,
        "-DCMAKE_OSX_DEPLOYMENT_TARGET=15.0", "-DCMAKE_BUILD_TYPE=Release",
        "-DSDL_SOURCE=" + str(args.source), "-DUNIT=" + str(unit),
        "-DSTDLIB=" + str(args.compiler.parent / "stdlib"),
        "-DWB_CHECKS=" + ("ON" if args.checks else "OFF"))
    run("cmake", "--build", build, "--target", "Workbench")
    app = work / "Workbench.app"
    shutil.copytree(build / "Workbench.app", app, symlinks=True)
    shutil.copytree(work / "assets", app / "Notices")
    run("codesign", "--force", "--sign", "-", app)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--header", required=True, type=Path)
    parser.add_argument("--cache", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--ndk", type=Path, help="Android NDK on Linux, omit for iOS Simulator on macOS")
    parser.add_argument("--checks", action="store_true", help="test-only allocation and event checks")
    args = parser.parse_args()
    for name in ("compiler", "header", "cache", "output", "ndk"):
        if getattr(args, name):
            setattr(args, name, getattr(args, name).resolve())
    if args.output.exists() or args.output.is_symlink():
        parser.error("choose a fresh output directory")
    args.source = extract(args.cache)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        stage = Path(tmp) / "bundle"
        stage.mkdir()
        prepare(stage,args)
        if args.ndk:
            android(args,stage)
        else:
            ios(args,stage)
        stage.rename(args.output)
