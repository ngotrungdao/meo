#!/usr/bin/env python3
"""Opt-in ABI-v2 compatibility comparison; compiler provenance is unverified."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import hashlib
import os
import platform as host_platform
import shutil
import subprocess
import sys
import tempfile

from tests import ROOT
from tests.interop.abi.abi_v2_tests import BASELINE, check_versions, compile_clients
from tests.stdlib.packages.library_package_tests import elf_exports, pe_exports


EMITTER = Path("compiler/src/codegen/c/emit_c.c")
FROZEN_FILES = ("exports.h", "client.c", "client.cpp", "exports.meo", "version.c")


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def git_output(repo, *arguments):
    return subprocess.run(["git", "-C", str(repo), *arguments], check=True,
                          capture_output=True, timeout=30).stdout


def verify_revision_evidence(repo, old_revision):
    if len(old_revision) != 40:
        raise RuntimeError("--old-revision must be a full 40-character commit ID")
    git_output(repo, "cat-file", "-e", old_revision + "^{commit}")
    historical_emitter = git_output(repo, "show", old_revision + ":" + EMITTER.as_posix())
    current_emitter = (repo / EMITTER).read_bytes()
    if b"MEO_ABI_VERSION_MAJOR != 2" not in historical_emitter:
        raise RuntimeError(
            f"Revision {old_revision} source lacks the ABI major 2 marker in {EMITTER}")
    if historical_emitter == current_emitter:
        raise RuntimeError(
            f"Revision {old_revision} has identical C export/code-generation "
            f"source to the current worktree ({EMITTER}); choose a meaningful older revision")
    current_revision = git_output(repo, "rev-parse", "HEAD").decode("ascii").strip()
    if current_revision == old_revision:
        raise RuntimeError("The historical and current source revisions must differ")
    print(f"Candidate old revision source (not linked to compiler): {old_revision}; {EMITTER} sha256="
          f"{hashlib.sha256(historical_emitter).hexdigest()}", flush=True)
    print(f"Candidate current source (not linked to compiler): {current_revision} plus current worktree; {EMITTER} sha256="
          f"{hashlib.sha256(current_emitter).hexdigest()}", flush=True)
    return current_revision


def configure_c_driver(root, cc, sysroot, env, platform_name):
    if platform_name != "windows":
        env["MEO_CLANG"] = str(cc)
        return cc
    if not sysroot:
        raise RuntimeError("--sysroot is required on Windows")
    private_cc = root / "clang.exe"
    shutil.copyfile(cc, private_cc)
    resource = subprocess.run([str(cc), "--no-default-config", "-print-resource-dir"],
                              check=True, capture_output=True, text=True, timeout=30).stdout.strip()
    (root / "clang.cfg").write_text(
        '--target=x86_64-w64-windows-gnu\n'
        f'--sysroot="{sysroot.resolve().as_posix()}"\n'
        f'--ld-path="{(cc.parent / "ld.lld.exe").as_posix()}"\n'
        f'-resource-dir="{Path(resource).as_posix()}"\n'
        '-rtlib=libgcc\n-static\n-Wl,--dynamicbase\n', encoding="utf-8")
    return private_cc


def build_library(root, label, compiler, source, env, library_name):
    package = root / label
    source_path = package / "src" / "exports" / "lib.meo"
    source_path.parent.mkdir(parents=True)
    (package / "meo.toml").write_text(
        "[package]\nname = 'exports'\nkind = 'library'\n", encoding="utf-8")
    source_path.write_text(source, encoding="utf-8")
    result = subprocess.run([str(compiler), "build"], cwd=package, env=env,
                            check=True, capture_output=True, text=True, timeout=180)
    library = Path(result.stdout.strip()) / library_name
    if not library.is_file():
        raise RuntimeError(f"{label} compiler did not produce the expected library: {library}")
    return library


def compile_major_version_check(root, cc, env):
    source = root / "abi-major-version.c"
    source.write_text(
        "#include <stdint.h>\n#include <stdio.h>\n#include <stdlib.h>\n"
        "#ifdef _WIN32\n"
        "__declspec(dllimport) uint32_t meo_p7_exports_abi_version(void);\n"
        "#else\n"
        "extern uint32_t meo_p7_exports_abi_version(void);\n"
        "#endif\n"
        "__attribute__((constructor)) static void check_version(void) {\n"
        "    uint32_t version = meo_p7_exports_abi_version();\n"
        "    if (version < UINT32_C(0x00020000) || version >= UINT32_C(0x00030000)) {\n"
        "        fputs(\"incompatible ABI major version\\n\", stderr); exit(87);\n"
        "    }\n"
        "}\n", encoding="utf-8")
    obj = root / "abi-major-version.o"
    subprocess.run([str(cc), "-std=c11", "-c", str(source), "-o", str(obj)],
                   env=env, check=True, capture_output=True, timeout=120)
    return obj


def build_and_run_clients(root, cc, objects, major_version_obj, deployment, library,
                          env, platform_name):
    deployed_library = deployment / library.name
    shutil.copyfile(library, deployed_library)
    if sha256(deployed_library) != sha256(library):
        raise RuntimeError("The old-compiler library was not installed byte-for-byte")
    deployed_path = deployed_library.resolve()
    child_env = dict(env)
    if platform_name == "linux":
        child_env["LD_LIBRARY_PATH"] = str(deployment)
    elif platform_name == "macos":
        for name in tuple(child_env):
            if name.startswith("DYLD_"):
                child_env.pop(name)

    image_probe = root / "abi_upgrade_image_probe.o"
    subprocess.run([str(cc), "-std=c11",
                    *([] if platform_name == "windows" else ["-fPIC"]),
                    "-c", str(BASELINE.parent / "providers/abi_upgrade_image_probe.c"),
                    "-o", str(image_probe)], env=child_env, check=True,
                   capture_output=True, timeout=120)
    executables = []
    for obj, linker in objects:
        executable = deployment / (
            obj.stem + (".exe" if platform_name == "windows" else ".out"))
        rpath = (["-Xlinker", "-rpath", "-Xlinker", str(deployment)]
                 if platform_name == "macos" else
                 ["-Wl,-rpath," + str(deployment)] if platform_name == "linux" else [])
        subprocess.run(
            [str(linker), str(obj), str(image_probe), str(major_version_obj),
             str(deployed_library), *rpath,
             *(["-ldl"] if platform_name == "linux" else []), "-o", str(executable)],
            env=child_env, check=True, capture_output=True, timeout=120)
        executables.append((executable, sha256(executable)))

    def run_phase(phase):
        for executable, digest in executables:
            if sha256(executable) != digest:
                raise RuntimeError(f"Old-client executable changed before {phase}: {executable}")
            result = subprocess.run([str(executable)], cwd=deployment, env=child_env,
                                    capture_output=True, text=True, encoding="utf-8",
                                    timeout=60)
            if result.returncode:
                raise RuntimeError(
                    f"Frozen old-header client failed {phase}: {result.returncode}\n"
                    f"{result.stdout}{result.stderr}")
            if sha256(executable) != digest:
                raise RuntimeError(f"Old-client executable changed during {phase}: {executable}")
            lines = result.stdout.splitlines()
            image_prefix, additive_prefix = "ABI_UPGRADE_IMAGE=", "ABI_UPGRADE_ADDITIVE="
            images = [line[len(image_prefix):] for line in lines if line.startswith(image_prefix)]
            additions = [line[len(additive_prefix):] for line in lines
                         if line.startswith(additive_prefix)]
            if (len(images) != 1 or len(additions) != 1 or additions[0] != "0" or
                    Path(images[0]).resolve() != deployed_path):
                raise RuntimeError(
                    f"{phase} loaded the wrong library image or export set: {result.stdout!r}")
            print(f"PASS {executable.name}: {phase}; image={images[0]}; "
                  f"sha256={digest}", flush=True)

    run_phase("old-compiler-library run")
    return deployed_library, run_phase, child_env, executables


def main():
    parser = argparse.ArgumentParser(
        description=__doc__,
        epilog="Git source checks and artifact hashes do not verify either compiler's origin.")
    parser.add_argument("--old-compiler", type=Path, required=True,
                        help="Caller-supplied old compiler; origin is unverified")
    parser.add_argument("--old-revision", required=True,
                        help="Caller-supplied, unverified origin metadata: full local Git commit")
    parser.add_argument("--current-compiler", type=Path, required=True,
                        help="Caller-supplied current compiler; worktree origin is unverified")
    parser.add_argument("--acknowledge-unverified-provenance", action="store_true",
                        required=True,
                        help="Acknowledge neither compiler's source provenance is verified")
    parser.add_argument("--cc", type=Path, required=True, help="Clang C/C++ driver")
    parser.add_argument("--sysroot", type=Path, help="Windows MinGW sysroot")
    parser.add_argument("--repo", type=Path, default=ROOT,
                        help="Local Git repository for candidate source checks, not compiler provenance")
    args = parser.parse_args()

    old_compiler, current_compiler = args.old_compiler.resolve(), args.current_compiler.resolve()
    cc, repo = args.cc.resolve(), args.repo.resolve()
    platform_name = ("windows" if os.name == "nt" else
                     "macos" if sys.platform == "darwin" else "linux")
    machine = host_platform.machine().lower()
    if platform_name == "windows" and machine not in ("amd64", "x86_64"):
        parser.error("The frozen cross-generation baseline targets Windows x64")
    if platform_name == "linux" and machine not in ("amd64", "x86_64"):
        parser.error("The frozen cross-generation baseline targets Linux x64")
    if platform_name == "macos" and machine not in ("arm64", "aarch64"):
        parser.error("The frozen cross-generation baseline targets Apple Silicon macOS")
    if not old_compiler.is_file() or not current_compiler.is_file() or not cc.is_file():
        parser.error("Both compiler binaries and the C/C++ driver must exist")
    if args.sysroot and not args.sysroot.is_dir():
        parser.error("--sysroot must be an existing directory")

    print("UNVERIFIED PROVENANCE: compiler origins and revision associations are "
          "caller-supplied metadata; source checks and hashes do not verify them.",
          flush=True)
    verify_revision_evidence(repo, args.old_revision)
    old_compiler_digest, current_compiler_digest = sha256(old_compiler), sha256(current_compiler)
    if old_compiler_digest == current_compiler_digest:
        raise RuntimeError("Old and current compiler artifacts are byte-identical")
    print(f"Compiler artifacts: old={old_compiler_digest} ({old_compiler}); "
          f"current={current_compiler_digest} ({current_compiler}); origins unverified",
          flush=True)

    frozen_digests = {name: sha256(BASELINE / name) for name in FROZEN_FILES}
    with tempfile.TemporaryDirectory(prefix="meo-abi-cross-generation-") as directory:
        root = Path(directory)
        temporary = root / "temp"
        temporary.mkdir()
        env = dict(os.environ)
        env["TEMP"] = env["TMP"] = env["TMPDIR"] = str(temporary)
        test_cc = configure_c_driver(root, cc, args.sysroot, env, platform_name)
        objects = compile_clients(root, test_cc, test_cc, env)
        major_version_obj = compile_major_version_check(root, test_cc, env)
        library_name = {"windows": "exports.dll", "linux": "libexports.so",
                        "macos": "libexports.dylib"}[platform_name]
        frozen_source = (BASELINE / "exports.meo").read_text(encoding="utf-8")
        old_library = build_library(root, "old-compiler-package", old_compiler, frozen_source,
                                    env, library_name)
        current_library = build_library(root, "current-package", current_compiler, frozen_source,
                                        env, library_name)

        def exports(path):
            if platform_name == "macos":
                result = subprocess.run(["nm", "-gjU", str(path)], check=True,
                                        capture_output=True, text=True, timeout=30)
                return {name[1:] if name.startswith("_") else name
                        for name in result.stdout.splitlines()}
            return (pe_exports if platform_name == "windows" else elf_exports)(path)

        old_exports, current_exports = exports(old_library), exports(current_library)
        version_symbol = "meo_p7_exports_abi_version"
        if version_symbol not in old_exports or old_exports != current_exports:
            raise RuntimeError(
                f"Old/current compiler export sets differ: {old_exports ^ current_exports}")
        old_library_digest, current_library_digest = sha256(old_library), sha256(current_library)
        print(f"Generated libraries: old-compiler={old_library_digest}; "
              f"current={current_library_digest}; exports={len(old_exports)}", flush=True)
        check_versions(root, test_cc, old_library, env, platform_name)
        check_versions(root, test_cc, current_library, env, platform_name)

        deployment = root / "deployment"
        deployment.mkdir()
        deployed_library, run_phase, child_env, executables = build_and_run_clients(
            root, test_cc, objects, major_version_obj, deployment, old_library, env,
            platform_name)
        staged = deployment / (deployed_library.name + ".replacement")
        shutil.copyfile(current_library, staged)
        os.replace(staged, deployed_library)
        if sha256(deployed_library) != current_library_digest:
            raise RuntimeError("Current compiler library was not installed byte-for-byte")
        run_phase("current-library replacement run")

        if {name: sha256(BASELINE / name) for name in FROZEN_FILES} != frozen_digests:
            raise RuntimeError("The frozen ABI-v2 baseline changed during this test")
        print(f"PASS {platform_name}: unchanged C/C++ executables linked to the supplied "
              "old-compiler library also pass against the supplied current-compiler library; "
              "compiler origins remain UNVERIFIED", flush=True)


if __name__ == "__main__":
    main()
