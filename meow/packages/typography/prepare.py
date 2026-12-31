"""Prepare desktop shaping, bidi and grapheme support from pinned source archives."""
import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parent
HB = "harfbuzz-15.2.0"
SB = "SheenBidi-3.1.0"
UTF = "utf8proc-2.10.0"
PINS = {
    UTF: "6f4f1b639daa6dca9f80bc5db1233e9cbaa31a67790887106160b33ef743f136",
    HB: "4e0a74d85b38a5ade5e4556e00d07fbfb9fa6b0ef24816949d46518fea89e2df",
    SB: "623545ee563622f60e87a8bdb9c4ae708d979416dcaad10d497ac06c5cd5dac1",
}


def extract(cache, work, name):
    path = cache / (name + ".tar.gz")
    if hashlib.sha256(path.read_bytes()).hexdigest() != PINS[name]:
        raise ValueError(f"{path}: expected pinned {name}")
    with tarfile.open(path, "r:gz") as archive:
        for entry in archive:
            base, _, rel = entry.name.partition("/")
            if base != name or not entry.isfile() or not rel.startswith(
                    ("src/", "Headers/", "Source/", "COPYING", "LICENSE", "utf8proc")):
                continue
            target = work / entry.name
            target.parent.mkdir(exist_ok=True, parents=True)
            with archive.extractfile(entry) as src, target.open("wb") as out:
                shutil.copyfileobj(src, out)
    return work / name


def toolchain(compiler):
    if os.name != "nt":
        return ["/usr/bin/clang"], ["/usr/bin/clang++"], "/usr/bin/ar"
    base = compiler.resolve().parent
    tools, mingw = base / "llvm/bin", base / "mingw"
    headers, = (mingw / "include/c++").iterdir()
    cc = [tools / "clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
          f"--sysroot={mingw}"]
    return cc, [*cc, "-isystem", headers, "-isystem", headers / "x86_64-w64-mingw32"], tools / "llvm-ar.exe"


def stage(cache, compiler, destination):
    if destination.exists() or destination.is_symlink():
        raise FileExistsError("choose a fresh typography directory")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent) as tmp:
        work = Path(tmp).resolve()
        hb, sb = extract(cache, work, HB), extract(cache, work, SB)
        utf = extract(cache, work, UTF)
        cc, cxx, ar = toolchain(compiler)
        flags = ["-O1", "-DNDEBUG", "-c"]
        if sys.platform != "win32":
            # Use the POSIX mutex implementation. The provider links into
            # a C program without the C++ standard library at runtime.
            flags += ["-fPIC", "-DHAVE_PTHREAD"]
        # Only the C ABI is linked by Meo. Keep HarfBuzz's atexit cleanup.
        unity = work / "render.cc"
        unity.write_text('#include "harfbuzz.cc"\n#include "hb-raster-draw.cc"\n'
                         '#include "hb-raster-image.cc"\n', encoding="ascii")
        subprocess.run([*cxx, *flags, "-std=c++17", "-fno-exceptions", "-fno-rtti",
                        "-DHAVE_ATEXIT", "-DHB_NO_MMAP", "-DHB_NO_GETENV", "-DHB_NO_SETLOCALE",
                        "-I", hb / "src", unity, "-o", work / "hb.o"], check=True)
        subprocess.run([*cc, *flags, "-std=c11", "-DSB_CONFIG_UNITY",
                        "-I", sb / "Headers", "-I", sb / "Source", sb / "Source/SheenBidi.c",
                        "-o", work / "sb.o"], check=True)
        pkg = work / "typography"
        sdk = pkg / "sdk"
        sdk.mkdir(parents=True)
        subprocess.run([*cc, *flags, "-std=c11", "-DUTF8PROC_STATIC", "-c", utf / "utf8proc.c",
                        "-o", work / "utf.o"], check=True)
        subprocess.run([*cc, *flags, "-std=c11", "-I", utf, "-I", hb / "src", "-I", sb / "Headers",
                        ROOT / "native/line.c", "-o", work / "line.o"], check=True)
        manifest = (ROOT / "meo.toml").read_text(encoding="utf8")
        objects = [work / "hb.o", work / "sb.o", work / "utf.o"]
        if sys.platform == "darwin":
            # Keep private C++ references inside the provider, as in the
            # SDL adapter. Only the declared C entry points are public.
            lib = sdk / "libmeotext.dylib"
            subprocess.run([*cc, "-dynamiclib", work / "line.o", *objects,
                            "-Wl,-exported_symbol,_mf_*", "-install_name",
                            "@loader_path/" + lib.name, "-o", lib], check=True)
            manifest = manifest.replace("sdk/render.a", "sdk/" + lib.name)
        else:
            objects.insert(0, work / "line.o")
        # The diagnostic build links the two engines with a tracked line.c.
        subprocess.run([ar, "rcs", sdk / "render.a", *objects], check=True)
        for header in (hb / "src").glob("hb*.h"):
            shutil.copyfile(header, sdk / header.name)
        shutil.copytree(sb / "Headers/SheenBidi", sdk / "SheenBidi")
        shutil.copyfile(hb / "COPYING", sdk / "HarfBuzz-COPYING")
        shutil.copyfile(sb / "LICENSE", sdk / "SheenBidi-LICENSE")
        shutil.copyfile(utf / "LICENSE.md", sdk / "utf8proc-LICENSE.md")
        shutil.copyfile(utf / "utf8proc.h", sdk / "utf8proc.h")
        for name in ("native", "src"):
            shutil.copytree(ROOT / name, pkg / name)
        (pkg / "meo.toml").write_text(manifest, encoding="utf8")
        pkg.rename(destination)
        print("PASS staged", HB, SB, destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cache", required=True, type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    stage(args.cache, args.compiler, args.destination)
