#!/usr/bin/env python3
"""Focused frozen-ABI upgrade lane, including version/behavior/search controls."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import shutil
import subprocess
import sys
import tempfile

from tests.interop.abi.abi_v2_tests import (BASELINE, check_versions, compile_clients,
                          exercise_additive_binary_upgrade, run_clients)
from tests.stdlib.packages.library_package_tests import elf_exports, pe_exports


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="Clang C/C++ driver")
    parser.add_argument("--sysroot", type=Path, help="Windows MinGW sysroot")
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    platform = "windows" if os.name == "nt" else "macos" if sys.platform == "darwin" else "linux"
    if platform == "windows" and not args.sysroot:
        parser.error("--sysroot is required on Windows")
    with tempfile.TemporaryDirectory(prefix="meo-abi-upgrade-") as directory:
        root = Path(directory)
        env = dict(os.environ)
        temporary = root / "temp"
        temporary.mkdir()
        env["TEMP"] = env["TMP"] = env["TMPDIR"] = str(temporary)
        if platform == "windows":
            # Private driver/config: never install a config in shared tooling.
            private_cc = root / "clang.exe"
            shutil.copyfile(cc, private_cc)
            # The bundled Clang launcher delegates to its versioned sibling.
            for sibling in cc.parent.glob("clang-[0-9]*.exe"):
                shutil.copyfile(sibling, root / sibling.name)
            env["PATH"] = str(cc.parent) + os.pathsep + env.get("PATH", "")
            resource = subprocess.run([str(cc), "--no-default-config", "-print-resource-dir"],
                                      check=True, capture_output=True, text=True).stdout.strip()
            (root / "clang.cfg").write_text(
                '--target=x86_64-w64-windows-gnu\n'
                f'--sysroot="{args.sysroot.resolve().as_posix()}"\n'
                f'--ld-path="{(cc.parent / "ld.lld.exe").as_posix()}"\n'
                f'-resource-dir="{Path(resource).as_posix()}"\n'
                '-rtlib=libgcc\n-static\n-Wl,--dynamicbase\n', encoding="utf-8")
            cc = private_cc
        else:
            env["MEO_CLANG"] = str(cc)
        objects = compile_clients(root, cc, cc, env)
        package = root / "baseline"
        source = package / "src" / "exports" / "lib.meo"
        source.parent.mkdir(parents=True)
        (package / "meo.toml").write_text(
            "[package]\nname = 'exports'\nkind = 'library'\n", encoding="utf-8")
        library_name = {"windows": "exports.dll", "linux": "libexports.so",
                        "macos": "libexports.dylib"}[platform]

        def build(text):
            source.write_text(text, encoding="utf-8")
            result = subprocess.run([str(compiler), "build"], cwd=package, env=env,
                                    check=True, capture_output=True, text=True, timeout=120)
            return Path(result.stdout.strip()) / library_name

        def exports(path):
            if platform == "macos":
                result = subprocess.run(["nm", "-gjU", str(path)], check=True,
                                        capture_output=True, text=True, timeout=30)
                return {name[1:] if name.startswith("_") else name
                        for name in result.stdout.splitlines()}
            return (pe_exports if platform == "windows" else elf_exports)(path)

        baseline = (BASELINE / "exports.meo").read_text(encoding="utf-8")
        original = build(baseline)
        original_bytes = original.read_bytes()
        run_clients(root, objects, original, env, platform)
        check_versions(root, cc, original, env, platform)
        changed = baseline.replace("return aValue + bValue;", "return aValue + bValue + 1;")
        if changed == baseline:
            raise RuntimeError("Behavior negative control did not change the source")
        run_clients(root, objects, build(changed), env, platform, negative=True)
        exercise_additive_binary_upgrade(
            root, objects, original,
            lambda: build(baseline + '\nexport "C" int64 additive(int64 valueData) '
                          '{ return valueData + 77; }\n'),
            env, platform, exports(original), "meo_p7_exports_additive", exports)
        if original.read_bytes() != original_bytes:
            raise RuntimeError("Original build changed during validation")
        print(f"PASS {platform}: frozen C/C++, version, behavior, upgrade and wrong-search controls")


if __name__ == "__main__":
    main()
