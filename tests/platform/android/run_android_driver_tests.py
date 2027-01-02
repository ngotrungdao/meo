#!/usr/bin/env python3
"""Verify Linux-hosted Android target builds with an installed Linux NDK."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import shlex
import shutil
import subprocess
import tempfile
import uuid

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--ndk", type=Path, required=True)
    parser.add_argument("--adb", type=Path)
    parser.add_argument("--serial")
    args = parser.parse_args()
    if bool(args.adb) != bool(args.serial):
        parser.error("--adb and --serial must be provided together")
    compiler = args.compiler.resolve()
    tools = args.ndk.resolve() / "toolchains" / "llvm" / "prebuilt" / "linux-x86_64" / "bin"
    clang, ar, readelf = tools / "clang", tools / "llvm-ar", tools / "llvm-readelf"

    def run(command, cwd, environment=None, status=0):
        result = subprocess.run([str(value) for value in command], cwd=cwd, env=environment,
                                capture_output=True, text=True, timeout=120)
        if result.returncode != status:
            raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
        return result

    with tempfile.TemporaryDirectory(prefix="meo-android-driver-") as directory:
        root = Path(directory)
        source, header, provider = root / "main.meo", root / "api.h", root / "provider.c"
        source.write_text("import std.console { print }; void main() { print(42); }\n", encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")
        provider.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a + b; }\n",
                            encoding="utf-8")
        products = {}
        for arch, target, machine in (("x86_64", "android-x86_64", 62),
                                       ("aarch64", "android-arm64", 183)):
            output = root / arch
            output.mkdir()
            backend = tools / f"{arch}-linux-android35-clang"
            environment = dict(os.environ, MEO_CLANG=str(backend))
            executable = source.with_suffix("")

            def check_image(path):
                image = path.read_bytes()
                if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
                    raise RuntimeError(f"Incorrect Android target image: {path}")
                if "/system/bin/linker64" not in run([readelf, "-l", path], root).stdout:
                    raise RuntimeError(f"Incorrect Android interpreter: {path}")

            run([compiler, "--target", target, source], root, environment)
            check_image(executable)
            shutil.copy2(executable, output / "simple")

            package = output / "package"
            app = package / "src" / "demo"
            app.mkdir(parents=True)
            (package / "meo.toml").write_text('[package]\nname = "demo"\nkind = "application"\n',
                                              encoding="utf-8")
            (app / "main.meo").write_text('module demo; import std.console { print }; void main() { print(42); }\n', encoding="utf-8")
            run([compiler, "build", "--target", target], package, environment)
            check_image(package / "build" / "demo")
            shutil.copy2(package / "build" / "demo", output / "package-simple")

            standalone = output / "library-package"
            library_source = standalone / "src" / "exports"
            library_source.mkdir(parents=True)
            (standalone / "meo.toml").write_text(
                '[package]\nname = "exports"\nkind = "library"\n', encoding="utf-8")
            shutil.copyfile(ROOT / "tests" / "interop/export/runtime/c_exports.meo", library_source / "exports.meo")
            bundle = Path(run([compiler, "build", "--target", target], standalone, environment).stdout.strip())
            library = bundle / "libexports.so"
            image = library.read_bytes()
            if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
                raise RuntimeError(f"Incorrect Android shared library: {library}")
            if "libexports.so" not in run([readelf, "-d", library], root).stdout:
                raise RuntimeError("Android shared library is missing its SONAME")
            shutil.copyfile(library, output / "libexports.so")
            for name, fixture in (("export-consumer", "c_export_consumer.c"),
                                  ("export-threads", "c_export_threads_consumer.c")):
                run([clang, f"--target={arch}-linux-android35", "-std=c99",
                     input_path(fixture), "-ldl", "-o", output / name], root)
            run([clang, f"--target={arch}-linux-android35", "-std=c99",
                 '-DMEO_TEST_HEADER="exports.h"', "-I", bundle,
                 ROOT / "tests" / "interop/export/providers/c_export_link_consumer.c", library,
                 "-o", output / "export-linked"], root)

            stock = output / "stock-package"
            shutil.copytree(ROOT / "examples" / "95_stock_library", stock)
            stock_bundle = Path(run([compiler, "build", "--target", target],
                                    stock, environment).stdout.strip())
            stock_library = stock_bundle / "libstock.so"
            image = stock_library.read_bytes()
            if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
                raise RuntimeError(f"Incorrect Android stock library: {stock_library}")
            shutil.copyfile(stock_library, output / "libstock.so")
            run([clang, f"--target={arch}-linux-android35", "-std=c99", "-I", stock_bundle,
                 stock / "consumer.c", stock_library, "-o", output / "stock-consumer"], root)
            check_image(output / "stock-consumer")

            obj, archive, shared = output / "provider.o", output / "provider.a", output / "libprovider.so"
            ndk_target = f"--target={arch}-linux-android35"
            run([clang, ndk_target, "-fPIC", "-c", provider, "-o", obj], root)
            run([ar, "rcs", archive, obj], root)
            run([clang, ndk_target, "-shared", "-fPIC", "-Wl,-soname,libprovider.so",
                 provider, "-o", shared], root)
            (library_source / "exports.meo").write_text(
                'module exports; extern "C" int64 add(int64 aValue, int64 bValue); '
                'export "C" int64 value() { unsafe { return add(19, 23); } }\n',
                encoding="utf-8")
            native_consumer = root / "native-library-consumer.c"
            native_consumer.write_text(
                '#include "exports.h"\n'
                'int main(void) { meo_context *context = 0; int64_t value = 0; '
                'if (meo_p7_exports_context_create(&context) || '
                'meo_p7_exports_value(context, &value) || value != 42 || '
                'meo_p7_exports_context_destroy(context)) return 1; return 0; }\n',
                encoding="utf-8")
            for kind, library in (("static", archive), ("shared", shared)):
                shutil.copyfile(header, standalone / "api.h")
                shutil.copyfile(library, standalone / library.name)
                (standalone / "meo.toml").write_text(
                    '[package]\nname = "exports"\nkind = "library"\n'
                    f"[native]\nheaders = ['api.h']\nlibraries = ['{library.name}']\n",
                    encoding="utf-8")
                native_bundle = Path(run([compiler, "build", "--target", target],
                                         standalone, environment).stdout.strip())
                library_output = native_bundle / "libexports.so"
                image = library_output.read_bytes()
                if image[:6] != b"\x7fELF\x02\x01" or int.from_bytes(image[18:20], "little") != machine:
                    raise RuntimeError(f"Incorrect Android native-dependent library: {library_output}")
                dynamic = run([readelf, "-d", library_output], root).stdout
                if "/proc/self/fd/" in dynamic or "/dev/fd/" in dynamic:
                    raise RuntimeError("Android library retained a transient provider path")
                if kind == "shared" and "libprovider.so" not in dynamic:
                    raise RuntimeError("Android library omitted its shared provider")
                output_dir = output / f"library-{kind}"
                output_dir.mkdir()
                shutil.copyfile(library_output, output_dir / "libexports.so")
                run([clang, ndk_target, "-std=c99", "-I", native_bundle, native_consumer,
                     library_output, "-o", output_dir / "consumer"], root)
            source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                              'void main() { unsafe { print(add(19, 23)); } }\n', encoding="utf-8")
            for kind, library in (("static", archive), ("shared", shared)):
                run([compiler, "--target", target, "--c-header", header, "--native-lib", library, source],
                    root, environment)
                check_image(executable)
                dynamic = run([readelf, "-d", executable], root).stdout
                if "/proc/self/fd/" in dynamic or "/dev/fd/" in dynamic:
                    raise RuntimeError("Android executable retained a transient provider path")
                if "ANDROID_REL" in dynamic or "(RELR)" in dynamic:
                    raise RuntimeError("Android native executable contains packed relocations")
                if kind == "shared" and "libprovider.so" not in dynamic:
                    raise RuntimeError("Android executable omitted its shared provider")
                shutil.copy2(executable, output / kind)
                shutil.copy2(header, package / header.name)
                shutil.copy2(library, package / library.name)
                (package / "meo.toml").write_text(
                    '[package]\nname = "demo"\nkind = "application"\n'
                    f"[native]\nheaders = ['api.h']\nlibraries = ['{library.name}']\n",
                    encoding="utf-8")
                (app / "main.meo").write_text("module demo; " + source.read_text(encoding="utf-8"),
                                               encoding="utf-8")
                run([compiler, "build", "--target", target], package, environment)
                check_image(package / "build" / "demo")
                shutil.copy2(package / "build" / "demo", output / f"package-{kind}")
            source.write_text("import std.console { print }; void main() { print(42); }\n", encoding="utf-8")
            products[arch] = output
            print(f"PASS Android {arch} source, package, static and shared provider builds", flush=True)

        executable = source.with_suffix("")
        previous = executable.read_bytes()
        wrong_backend = dict(os.environ, MEO_CLANG=shutil.which("gcc") or "gcc")
        result = run([compiler, "--target", "android-x86_64", source], root, wrong_backend, status=1)
        if "Android target requires an Android NDK API 35 backend" not in result.stderr:
            raise RuntimeError("Android target did not reject a non-Android backend")
        if executable.read_bytes() != previous:
            raise RuntimeError("Failed Android target build replaced an existing executable")
        wrong_arch = dict(os.environ, MEO_CLANG=str(tools / "x86_64-linux-android35-clang"))
        run([compiler, "--target", "android-arm64", source], root, wrong_arch, status=1)
        if executable.read_bytes() != previous:
            raise RuntimeError("Mismatched Android backend replaced an existing executable")
        wrong_api = dict(os.environ, MEO_CLANG=str(tools / "x86_64-linux-android34-clang"))
        result = run([compiler, "--target", "android-x86_64", source], root, wrong_api, status=1)
        if "Android target requires an Android NDK API 35 backend" not in result.stderr:
            raise RuntimeError("Android target accepted the wrong NDK API level")
        spoof = root / "linux-backend"
        gcc = shutil.which("gcc") or "gcc"
        spoof.write_text("#!/usr/bin/env python3\nimport os, sys\n"
                         f"os.execvp({gcc!r}, [{gcc!r}, '-D__ANDROID__', '-D__ANDROID_API__=35'] + "
                         "[arg for arg in sys.argv[1:] if arg != '-Wl,--pack-dyn-relocs=none'])\n",
                         encoding="utf-8")
        spoof.chmod(0o755)
        result = run([compiler, "--target", "android-x86_64", source], root,
                     dict(os.environ, MEO_CLANG=str(spoof)), status=1)
        if "did not produce an Android API 35 x86-64 executable" not in result.stderr:
            raise RuntimeError("Android target accepted a non-Android ELF interpreter")
        if executable.read_bytes() != previous:
            raise RuntimeError("Rejected Android backends replaced an existing executable")
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(19, 23)); } }\n', encoding="utf-8")
        linux_object, linux_archive = root / "linux-provider.o", root / "linux-provider.a"
        run([gcc, "-c", provider, "-o", linux_object], root)
        run([ar, "rcs", linux_archive, linux_object], root)
        result = run([compiler, "--target", "android-x86_64", "--c-header", header, "--native-lib",
                      linux_archive, source], root, dict(os.environ, MEO_CLANG=str(spoof)), status=1)
        if "did not produce an Android API 35 x86-64 executable" not in result.stderr:
            raise RuntimeError("Android native build accepted a non-Android ELF interpreter")
        if executable.read_bytes() != previous:
            raise RuntimeError("Rejected Android native backend replaced an existing executable")
        run([compiler, "--target", "android-x86_64", "--c-header", header, "--native-lib",
             products["aarch64"] / "provider.a", source], root, wrong_arch, status=1)
        if executable.read_bytes() != previous:
            raise RuntimeError("Rejected Android provider replaced an existing executable")
        result = run([compiler, "--target", "android-x86_64", "--emit-c", "--c-header", header, source],
                     root, wrong_backend, status=1)
        if "Android target requires an Android NDK API 35 backend" not in result.stderr:
            raise RuntimeError("Android header validation accepted a non-Android backend")

        if args.adb:
            device = (args.adb.resolve(), "-s", args.serial)
            abi = run([*device, "shell", "getprop", "ro.product.cpu.abi"], root).stdout.strip()
            arch = {"x86_64": "x86_64", "arm64-v8a": "aarch64"}.get(abi)
            if arch is None:
                raise RuntimeError(f"Unsupported Android device ABI: {abi}")
            remote = "/data/local/tmp/meo-target-" + uuid.uuid4().hex
            run([*device, "shell", "mkdir", remote], root)
            try:
                names = ("simple", "static", "shared", "package-simple", "package-static", "package-shared")
                library_names = ("libexports.so", "export-consumer", "export-threads", "export-linked",
                                 "libstock.so", "stock-consumer")
                for name in (*names, "libprovider.so", *library_names):
                    run([*device, "push", products[arch] / name, remote + "/" + name], root)
                run([*device, "shell", "chmod", "755", *[remote + "/" + name for name in
                    (*names, "export-consumer", "export-threads", "export-linked", "stock-consumer")]], root)
                for name in names:
                    command = f"LD_LIBRARY_PATH={shlex.quote(remote)} {shlex.quote(remote + '/' + name)}"
                    if run([*device, "shell", command], root).stdout.strip() != "42":
                        raise RuntimeError(f"Android {abi} {name} executable produced incorrect output")
                print(f"PASS Android {abi} target executables on emulator", flush=True)
                for name in ("export-consumer", "export-threads"):
                    result = run([*device, "shell", remote + "/" + name, remote + "/libexports.so"], root)
                    if "PASS C consumer:" not in result.stdout:
                        raise RuntimeError(f"Android {abi} {name} failed: {result.stdout}{result.stderr}")
                command = f"LD_LIBRARY_PATH={shlex.quote(remote)} {shlex.quote(remote + '/export-linked')}"
                run([*device, "shell", command], root)
                print(f"PASS Android {abi} library package C consumers", flush=True)
                command = f"LD_LIBRARY_PATH={shlex.quote(remote)} {shlex.quote(remote + '/stock-consumer')}"
                if run([*device, "shell", command], root).stdout.strip() != "widget: 5":
                    raise RuntimeError(f"Android {abi} stock consumer produced incorrect output")
                print(f"PASS Android {abi} stock library example", flush=True)
                for kind in ("static", "shared"):
                    run([*device, "push", products[arch] / f"library-{kind}" / "libexports.so",
                         remote + "/libexports.so"], root)
                    run([*device, "push", products[arch] / f"library-{kind}" / "consumer",
                         remote + "/native-library-consumer"], root)
                    run([*device, "shell", "chmod", "755", remote + "/native-library-consumer"], root)
                    command = (f"LD_LIBRARY_PATH={shlex.quote(remote)} "
                               f"{shlex.quote(remote + '/native-library-consumer')}")
                    run([*device, "shell", command], root)
                print(f"PASS Android {abi} libraries with static and shared providers", flush=True)
            finally:
                run([*device, "shell", "rm", "-f", *[remote + "/" + name for name in
                    (*names, "libprovider.so", *library_names, "native-library-consumer")]], root)
                run([*device, "shell", "rmdir", remote], root)


if __name__ == "__main__":
    main()
