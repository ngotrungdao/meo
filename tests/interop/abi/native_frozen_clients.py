"""Compile untouched ABI v2 clients before building today's library."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import tempfile

from tests.interop.projects.native_delivery_tests import MAC, ROOT, WINDOWS, put, run


def check(compiler, root):
    baseline = ROOT / "tests/interop/abi/abi_v2"
    clang = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
             "--sysroot=" + str(compiler.parent / "mingw")] if WINDOWS else []
    objects = []
    for client, standard in [("client.c", "c11"), ("client.cpp", "c++11")]:
        obj = root / (client + ".o")
        run(clang, *flags, "-std=" + standard, "-I", baseline, "-c", baseline / client,
            "-o", obj, cwd=root)
        objects.append(obj)
    app = root / "exports"
    (app / "src/exports").mkdir(parents=True)
    put(app / "meo.toml", '[package]\nname="exports"\nkind="library"\n')
    shutil.copyfile(baseline / "exports.meo", app / "src/exports/lib.meo")
    bundle = Path(run(compiler, "build", cwd=app).splitlines()[-1])
    library = bundle / ("exports.dll" if WINDOWS else "libexports.dylib" if MAC else "libexports.so")
    if WINDOWS:
        shutil.copyfile(library, root / library.name)
        flags += ["--ld-path=" + str(clang.parent / "ld.lld.exe"), "-rtlib=libgcc", "-static"]
    else:
        flags += ["-Xlinker", "-rpath", "-Xlinker", str(bundle)]
    for obj in objects:
        exe = root / (obj.name + (".exe" if WINDOWS else ".out"))
        run(clang, *flags, obj, library, "-o", exe, cwd=root)
        run(exe, cwd=root)
    print("PASS frozen ABI v2 C and C++ clients against current exports", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo frozen clients ") as folder:
        check(args.compiler.resolve(strict=True), Path(folder).resolve())
