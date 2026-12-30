"""Frozen ABI v2 clients; shared by the Windows/Linux and macOS package lanes."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import hashlib
import os
import shutil
import subprocess

BASELINE = TESTS / "interop/abi/abi_v2"


def compile_clients(root, cc, cpp, env):
    objects = []
    for source, compiler, standard in (("client.c", cc, "c11"), ("client.cpp", cpp, "c++11")):
        obj = root / (source + ".o")
        subprocess.run([str(compiler), "-std=" + standard, "-I", str(BASELINE), "-c",
                        str(BASELINE / source), "-o", str(obj)], env=env, check=True,
                       capture_output=True, timeout=120)
        objects.append((obj, compiler))
    return objects


def run_clients(root, objects, library, env, platform, negative=False):
    if platform == "windows":
        shutil.copyfile(library, root / library.name)
    child_env = dict(env)
    if platform == "linux":
        child_env["LD_LIBRARY_PATH"] = os.pathsep.join(
            filter(None, (str(library.parent), child_env.get("LD_LIBRARY_PATH"))))
    rpath = (["-Xlinker", "-rpath", "-Xlinker", str(library.parent)]
             if platform == "macos" else [])
    for obj, compiler in objects:
        executable = root / (obj.name + (".exe" if platform == "windows" else ".out"))
        subprocess.run([str(compiler), str(obj), str(library), *rpath, "-o", str(executable)],
                       env=child_env, check=True, capture_output=True, timeout=120)
        result = subprocess.run([str(executable)], cwd=root, env=child_env,
                                capture_output=True, text=True, timeout=60)
        if negative:
            if result.returncode != 1 or "meo_p7_exports_add(ctx, 19, 23" not in result.stderr:
                raise RuntimeError(f"Behavioral negative control was not detected: {result.returncode}\n{result.stderr}")
        elif result.returncode:
            raise RuntimeError(f"Frozen ABI client failed: {result.returncode}\n{result.stdout}{result.stderr}")


def check_windows_forwarded_export(root, cc, probe, env):
    """Prove a real PE forwarder resolves but is not owned by the importing image."""
    directory = root / "abi-upgrade-forwarder"
    directory.mkdir()
    target_source = directory / "target.c"
    target_source.write_text(
        "__declspec(dllexport) int meo_forward_anchor(void) { return 1; }\n"
        "__declspec(dllexport) int meo_forward_additive(void) { return 2; }\n",
        encoding="utf-8")
    target = directory / "meo_forward_target.dll"
    origin_source = directory / "origin.c"
    origin_source.write_text(
        "#include <stdint.h>\n"
        "__declspec(dllimport) int meo_forward_anchor(void);\n"
        "__declspec(dllexport) uint32_t meo_p7_exports_abi_version(void) "
        "{ return (uint32_t)meo_forward_anchor(); }\n", encoding="utf-8")
    definition = directory / "origin.def"
    definition.write_text(
        "LIBRARY meo_forward_origin\nEXPORTS\n"
        "meo_p7_exports_additive=meo_forward_target.meo_forward_additive\n",
        encoding="utf-8")
    origin = directory / "meo_forward_origin.dll"
    main = directory / "main.c"
    main.write_text(
        "#include <windows.h>\n#include <stdint.h>\n"
        "__declspec(dllimport) uint32_t meo_p7_exports_abi_version(void);\n"
        "int main(void) {\n"
        "    HMODULE origin = GetModuleHandleW(L\"meo_forward_origin.dll\");\n"
        "    HMODULE target = GetModuleHandleW(L\"meo_forward_target.dll\");\n"
        "    HMODULE owner = NULL;\n"
        "    FARPROC symbol = origin ? GetProcAddress(origin, \"meo_p7_exports_additive\") : NULL;\n"
        "    if (!meo_p7_exports_abi_version() || !target || !symbol ||\n"
        "        !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |\n"
        "                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,\n"
        "                            (LPCWSTR)(uintptr_t)symbol, &owner) ||\n"
        "        owner != target || owner == origin) return 1;\n"
        "    return 0;\n}\n", encoding="utf-8")
    executable = directory / "forward-probe.exe"
    for command in ([str(cc), "-shared", str(target_source), "-o", str(target)],
                    [str(cc), "-shared", str(origin_source), str(definition), str(target),
                     "-o", str(origin)],
                    [str(cc), str(main), str(probe), str(origin), "-o", str(executable)]):
        subprocess.run(command, env=env, check=True, capture_output=True, timeout=120)
    result = subprocess.run([str(executable)], cwd=directory, env=env, capture_output=True,
                            text=True, encoding="utf-8", timeout=60)
    lines = result.stdout.splitlines()
    prefix = "ABI_UPGRADE_IMAGE="
    if (result.returncode or len(lines) != 2 or not lines[0].startswith(prefix) or
            Path(lines[0][len(prefix):]).resolve() != origin.resolve() or
            lines[1] != "ABI_UPGRADE_ADDITIVE=0"):
        raise RuntimeError(f"Forwarded-export image probe failed: {result.returncode}\n"
                           f"{result.stdout}{result.stderr}")
    print("PASS Windows forwarded export resolves to another image and is rejected", flush=True)


def exercise_additive_binary_upgrade(root, objects, original_library, build_upgrade, env,
                                     platform, original_exports, added_symbol, export_reader):
    """Run frozen clients around an additive build and deployed-library replacement."""
    deployment = root / "abi-upgrade-deployment"
    deployment.mkdir()
    deployed_library = deployment / original_library.name
    shutil.copyfile(original_library, deployed_library)
    deployed_image_path = deployed_library.resolve()
    original_digest = hashlib.sha256(original_library.read_bytes()).digest()
    if deployed_library.read_bytes() != original_library.read_bytes():
        raise RuntimeError("The original library was not installed in the isolated deployment")
    if export_reader(deployed_library) != original_exports:
        raise RuntimeError("The deployed original library has an unexpected export set")

    child_env = dict(env)
    if platform == "linux":
        child_env["LD_LIBRARY_PATH"] = str(deployment)
    elif platform == "macos":
        for name in tuple(child_env):
            if name.startswith("DYLD_"):
                child_env.pop(name)
    # A separate object observes the import inside each process, without changing
    # the frozen client source/header or loading the expected image itself.
    probe = root / "abi-upgrade-image-probe.o"
    subprocess.run([str(objects[0][1]), "-std=c11",
                    *([] if platform == "windows" else ["-fPIC"]),
                    "-c", str(BASELINE.parent / "providers/abi_upgrade_image_probe.c"), "-o", str(probe)],
                   env=child_env, check=True, capture_output=True, timeout=120)
    if platform == "windows":
        check_windows_forwarded_export(root, objects[0][1], probe, child_env)
    executables = []
    for obj, compiler in objects:
        executable = deployment / (
            obj.stem + (".exe" if platform == "windows" else ".out"))
        rpath = (["-Xlinker", "-rpath", "-Xlinker", str(deployment)]
                 if platform == "macos" else
                 ["-Wl,-rpath," + str(deployment)] if platform == "linux" else [])
        subprocess.run([str(compiler), str(obj), str(probe), str(deployed_library), *rpath,
                        *(["-ldl"] if platform == "linux" else []),
                        "-o", str(executable)], env=child_env, check=True,
                       capture_output=True, timeout=120)
        executables.append((executable, hashlib.sha256(executable.read_bytes()).digest()))
        print(f"Linked once: {executable.name}; sha256={executables[-1][1].hex()}", flush=True)

    def validate_image(image, additive, expected_additive):
        if image.resolve() != deployed_image_path:
            raise RuntimeError(f"ABI upgrade loaded wrong image: {image}; expected {deployed_library}")
        if additive != expected_additive:
            raise RuntimeError(f"ABI upgrade loaded image additive={additive}, expected {expected_additive}")

    def run_frozen_clients(phase, expected_additive, environment=child_env, wrong_image=None):
        for executable, expected_digest in executables:
            if hashlib.sha256(executable.read_bytes()).digest() != expected_digest:
                raise RuntimeError(f"Frozen client executable changed before {phase}: {executable}")
            result = subprocess.run([str(executable)], cwd=deployment, env=environment,
                                    capture_output=True, text=True, encoding="utf-8", timeout=60)
            if result.returncode:
                raise RuntimeError(
                    f"Frozen client failed {phase}: {result.returncode}\n"
                    f"{result.stdout}{result.stderr}")
            if hashlib.sha256(executable.read_bytes()).digest() != expected_digest:
                raise RuntimeError(f"Frozen client executable changed during {phase}: {executable}")
            lines = result.stdout.splitlines()
            image_prefix = "ABI_UPGRADE_IMAGE="
            additive_prefix = "ABI_UPGRADE_ADDITIVE="
            images = [line[len(image_prefix):] for line in lines if line.startswith(image_prefix)]
            additions = [line[len(additive_prefix):] for line in lines
                         if line.startswith(additive_prefix)]
            if len(images) != 1 or len(additions) != 1 or additions[0] not in ("0", "1"):
                raise RuntimeError(f"Missing/invalid in-process image evidence: {result.stdout!r}")
            image, additive = Path(images[0]), additions[0] == "1"
            if wrong_image is None:
                validate_image(image, additive, expected_additive)
            else:
                # Require the actual failure mode, not a loader or application error.
                if not image.samefile(wrong_image) or additive:
                    raise RuntimeError(f"Wrong-search control did not load the original: {result.stdout}")
                try:
                    validate_image(image, additive, expected_additive)
                except RuntimeError as error:
                    if "loaded wrong image:" not in str(error):
                        raise
                else:
                    raise RuntimeError("Wrong-search control escaped the image assertion")
            print(f"PASS {executable.name}: {phase}; image={image}; additive={int(additive)}",
                  flush=True)

    run_frozen_clients("the original-library run", False)

    # Build the additive release only after old executables have passed against the original.
    upgraded_library = build_upgrade()
    if original_library.name != upgraded_library.name:
        raise RuntimeError("ABI upgrade libraries do not have the same deployment name")
    upgraded_exports = export_reader(upgraded_library)
    if added_symbol not in upgraded_exports or upgraded_exports != original_exports | {added_symbol}:
        raise RuntimeError(
            f"Additive library export set changed unexpectedly: "
            f"{upgraded_exports ^ (original_exports | {added_symbol})}")
    upgraded_digest = hashlib.sha256(upgraded_library.read_bytes()).digest()
    if original_digest == upgraded_digest:
        raise RuntimeError("Additive library build did not produce a different binary")

    # All client processes have exited before replacement; Windows must not replace a loaded DLL.
    staged_library = deployment / (original_library.name + ".replacement")
    shutil.copyfile(upgraded_library, staged_library)
    os.replace(staged_library, deployed_library)
    if hashlib.sha256(deployed_library.read_bytes()).digest() != upgraded_digest:
        raise RuntimeError("The additive library was not actually installed in the deployment directory")
    if deployed_library.read_bytes() != upgraded_library.read_bytes():
        raise RuntimeError("Deployed library bytes differ from the additive build")
    installed_exports = export_reader(deployed_library)
    if installed_exports != upgraded_exports or added_symbol not in installed_exports:
        raise RuntimeError(f"Installed additive library exports differ: {installed_exports ^ upgraded_exports}")

    run_frozen_clients("the additive-library replacement run", True)

    # Deliberately reproduce a search path pointing at the old build, without
    # relinking/replacing either executable or changing any global environment.
    wrong_env = dict(child_env)
    search_variable = {"windows": "PATH", "linux": "LD_LIBRARY_PATH",
                       "macos": "DYLD_LIBRARY_PATH"}[platform]
    wrong_env[search_variable] = os.pathsep.join(
        filter(None, (str(original_library.parent), wrong_env.get(search_variable))))
    saved_library = deployment / (deployed_library.name + ".saved")
    if platform == "windows":
        # Application-directory DLL lookup precedes PATH. Temporarily moving
        # only our deployed DLL makes the intentional wrong PATH effective.
        deployed_library.rename(saved_library)
    try:
        run_frozen_clients("the rejected wrong-search-path control", True,
                           wrong_env, original_library)
    finally:
        if platform == "windows":
            saved_library.rename(deployed_library)
    if hashlib.sha256(deployed_library.read_bytes()).digest() != upgraded_digest:
        raise RuntimeError("Wrong-search control changed the deployed replacement")
    run_frozen_clients("the restored deployment run", True)


def check_versions(root, cc, library, env, platform):
    executable = root / ("baseline-version.exe" if platform == "windows" else "baseline-version")
    subprocess.run([str(cc), "-std=c11", "-I", str(BASELINE), str(BASELINE / "version.c"),
                    "-o", str(executable), *(["-ldl"] if platform == "linux" else [])],
                   env=env, check=True, capture_output=True, timeout=120)

    def check(path, expected):
        result = subprocess.run([str(executable), str(path)], cwd=root, env=env,
                                capture_output=True, text=True, timeout=60)
        if result.returncode != expected:
            raise RuntimeError(f"Frozen version probe {path}: {result.returncode}, expected {expected}\n{result.stderr}")

    check(library, 0)
    for version, expected in ((None, 2), (0x00010000, 2), (0x00030000, 2), (0x00020001, 0)):
        source = root / "baseline-version-stub.c"
        source.write_text(
            "#include <stdint.h>\n#ifdef _WIN32\n#define EXPORT __declspec(dllexport)\n"
            "#else\n#define EXPORT __attribute__((visibility(\"default\")))\n#endif\n" +
            ("EXPORT uint32_t meo_p7_exports_abi_version(void) { return %du; }\n" % version
             if version is not None else "EXPORT int unrelated(void) { return 0; }\n"),
            encoding="utf-8")
        stub = root / ("baseline-version-stub.dll" if platform == "windows" else
                       "libbaseline-version-stub.dylib" if platform == "macos" else "libbaseline-version-stub.so")
        flags = ["-dynamiclib"] if platform == "macos" else ["-shared"]
        if platform == "linux":
            flags.append("-fPIC")
        subprocess.run([str(cc), *flags, str(source), "-o", str(stub)], env=env,
                       check=True, capture_output=True, timeout=120)
        check(stub, expected)


if __name__ == "__main__":
    import argparse
    import tempfile
    from tests.stdlib.packages.package_independence_tests import MAC, WINDOWS, run

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    cc = args.cc.resolve()
    platform = "windows" if WINDOWS else "macos" if MAC else "linux"
    with tempfile.TemporaryDirectory(prefix="abi-v2-") as tmp:
        root = Path(tmp)
        objects = compile_clients(root, cc, cc, os.environ)
        source = root / "src/exports/main.meo"
        source.parent.mkdir(parents=True)
        shutil.copyfile(BASELINE / "exports.meo", source)
        (root / "meo.toml").write_text('[package]\nname="exports"\nkind="library"\n')
        bundle = Path(run(root, args.compiler.resolve(), "build"))
        library = "exports.dll" if WINDOWS else "libexports.dylib" if MAC else "libexports.so"
        run_clients(root, objects, bundle / library, os.environ, platform)
        print("PASS frozen C and C++ clients")
