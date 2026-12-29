"""Stage a fresh offline SDL package. No downloads and no writes to an existing package."""
import argparse
from hashlib import sha256
from pathlib import Path
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ROOT = Path(__file__).resolve().parent
VERSION = "3.4.22"
SOURCE = "SDL3-" + VERSION
ARCHIVES = {
    SOURCE + ".tar.gz": "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427",
    SOURCE + "-win32-x64.zip": "274a51d063f1e66dc4a529af80e52e5f9de382be3f045b84f0560d76b277f417",
}
LIBS = {"win32": "SDL3.dll", "linux": "libSDL3.so.0", "darwin": "libSDL3.0.dylib"}


def verified(cache, filename):
    path = cache / filename
    if sha256(path.read_bytes()).hexdigest() != ARCHIVES[filename]:
        raise ValueError(f"{path}: SDL {VERSION} checksum mismatch")
    return path


def build(source, work, library):
    flags = ["-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_C_COMPILER=/usr/bin/clang", "-DSDL_SHARED=ON"]
    disabled = "STATIC TEST_LIBRARY TESTS EXAMPLES AUDIO CAMERA HAPTIC JOYSTICK SENSOR HIDAPI GPU DIALOG"
    if sys.platform == "linux":
        disabled += " WAYLAND OPENGL OPENGLES VULKAN X11_XTEST X11_XSCRNSAVER X11_XSYNC"
        flags.extend(["-DSDL_X11=ON", "-DSDL_X11_SHARED=ON"])
    out = work / "objects"
    subprocess.run(["cmake", "-S", source, "-B", out, *flags,
                    *["-DSDL_" + name + "=OFF" for name in disabled.split()]], check=True)
    subprocess.run(["cmake", "--build", out, "--target", "SDL3-shared"], check=True)
    shutil.copy2(out / library.name, library)
    if sys.platform == "darwin":
        subprocess.run(["install_name_tool", "-id", "@loader_path/" + library.name, library], check=True)
        subprocess.run(["codesign", "-s", "-", "--force", library], check=True)


def stage(cache, destination):
    machine = platform.machine().lower()
    if sys.platform not in LIBS or machine not in (
            ("arm64",) if sys.platform == "darwin" else ("amd64", "x86_64")):
        raise ValueError(f"unsupported desktop target {sys.platform}/{machine}")
    if destination.exists() or destination.is_symlink():
        raise FileExistsError(f"use a fresh package path: {destination}")
    archive = verified(cache, SOURCE + ".tar.gz")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as scratch:
        work = Path(scratch).resolve()
        package = work / "sdl"
        for name in ("src", "native"):
            shutil.copytree(ROOT / name, package / name)
        sdk = package / "sdk"
        sdk.mkdir()
        library = sdk / LIBS[sys.platform]
        with tarfile.open(archive, "r:gz") as tar:
            # Only the exact digest-pinned upstream release is accepted.
            if hasattr(tarfile, "data_filter"):
                tar.extractall(work, filter="data")
            else:
                tar.extractall(work)
        source = work / SOURCE
        shutil.copytree(source / "include/SDL3", sdk / "include/SDL3")
        shutil.copyfile(source / "LICENSE.txt", sdk / "LICENSE.txt")
        if sys.platform == "win32":
            with zipfile.ZipFile(verified(cache, SOURCE + "-win32-x64.zip")) as bundle:
                library.write_bytes(bundle.read(library.name))
        else:
            build(source, work, library)
        template = "meo.toml.in"
        if sys.platform == "darwin":
            # Meo's deferred dylib binding covers declared entry points. Keep
            # the private SDL calls inside an independently linked adapter.
            template = "macos.toml.in"
            adapter = sdk / "libmeosdl.dylib"
            subprocess.run(["/usr/bin/clang", "-std=c11", "-dynamiclib", "-I", sdk / "include",
                            package / "native/bridge.c", library, "-install_name",
                            "@loader_path/" + adapter.name, "-o", adapter], check=True)
        manifest = (ROOT / template).read_text(encoding="utf8")
        (package / "meo.toml").write_text(manifest.replace("@LIB@", library.name), encoding="utf8")
        package.rename(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cache", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    stage(args.cache, args.destination)
