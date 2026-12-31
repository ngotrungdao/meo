"""Stage both Android ABIs for the shared Gradle project on a Linux host."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import re
import shutil
import tempfile

from tests.integration.mobile.mobile import ROOT, SAMPLE, build, run


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ledger", action="store_true",
                        help="stage a diagnostic build checking every UI context teardown")
    for name in ("compiler", "ndk", "output"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    tools = args.ndk.resolve() / "toolchains/llvm/prebuilt/linux-x86_64/bin"
    dest = args.output.resolve()
    dest.parent.mkdir(parents=True, exist_ok=True)
    if dest.exists():
        parser.error("use a new output directory")
    with tempfile.TemporaryDirectory(dir=dest.parent) as name:
        stage = Path(name)
        if args.ledger:
            build(args.compiler.resolve(), stage, True)
            (stage / "unit.c").rename(stage / "program.c")
        for abi, arch, machine in (("x86_64", "x86_64", 62), ("arm64-v8a", "aarch64", 183)):
            target = "android-arm64" if machine == 183 else "android-x86_64"
            clang = tools / (arch + "-linux-android35-clang")
            env = dict(os.environ, MEO_CLANG=str(clang))
            folder = stage / "libs" / abi
            folder.mkdir(parents=True)
            with tempfile.TemporaryDirectory() as tmp:
                pkg = Path(tmp) / "shared"
                shutil.copytree(SAMPLE, pkg, ignore=shutil.ignore_patterns("build", "meo.lock"))
                bundle = Path(run(args.compiler.resolve(), "build", "--target", target, cwd=pkg, env=env))
                if args.ledger:
                    run(clang, "-shared", "-fPIC", "-Wl,--no-undefined", "-Wl,-soname,libshared.so",
                        "-I", stage, ROOT / "tests/integration/mobile/providers/shared_ui_ledger.c",
                        "-lm", "-o", folder / "libshared.so", cwd=pkg)
                else:
                    shutil.copy2(bundle / "libshared.so", folder)
                run(clang, "-shared", "-fPIC", "-Wl,--no-undefined", "-Wl,-soname,libbridge.so",
                    "-I", bundle, ROOT / "meow/applications/android_consumer/bridge.c",
                    "-L", folder, "-lshared", "-o", folder / "libbridge.so", cwd=pkg)
            for library in folder.glob("*.so"):
                data = library.read_bytes()
                info = run(tools / "llvm-readelf", "-d", library, cwd=stage)
                symbols = run(tools / "llvm-nm", "-D", "--defined-only", library, cwd=stage)
                notes = run(tools / "llvm-readelf", "-x", ".note.android.ident", library, cwd=stage)
                required = ({"meo_p6_shared_" + name for name in
                             ("abi_version", "next", "report", "context_create", "context_destroy",
                              "last_error", "buffer_release")} if library.name == "libshared.so"
                            else {"Java_org_meo_shared_Bridge_reportBytes"})
                needed = set(re.findall(r"\(NEEDED\).*?\[(.*?)\]", info))
                if library.name == "libshared.so" and args.ledger != ("shared_checked_destroy_impl" in symbols.split()):
                    raise RuntimeError("unexpected allocation instrumentation in " + str(library))
                if (data[:6] != b"\x7fELF\x02\x01" or int.from_bytes(data[18:20], "little") != machine
                        or not re.search(r"\(SONAME\).*?\[" + re.escape(library.name) + r"\]", info)
                        or not re.search(r"6f696400\s+23000000", notes)
                        or not required.issubset(symbols.split())
                        or not needed.issubset({"libc.so", "libm.so", "libdl.so", "libshared.so"})
                        or ("libshared.so" in needed) != (library.name == "libbridge.so")):
                    raise RuntimeError(f"invalid library {library}: {info}\n{symbols}\n{notes}")
                print("PASS", abi, library.name, len(data), "API 35", sorted(needed), flush=True)
        (stage / "libs").rename(dest)


if __name__ == "__main__":
    main()
