#!/usr/bin/env python3
"""Exercise the Linux ARM64 driver natively, through QEMU, or as a cross-target."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile

from tests.runtime.cases.run_runtime_cases import ALLOCATION_FAILURE


ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True, help="ARM64 C compiler")
    parser.add_argument("--clang", type=Path, required=True, help="Clang executable")
    parser.add_argument("--qemu", type=Path, help="qemu-aarch64 executable")
    parser.add_argument("--sysroot", type=Path, help="ARM64 runtime loader and libraries")
    parser.add_argument("--host-cc", type=Path, help="host C compiler for negative backend tests")
    parser.add_argument("--host-clang", type=Path, help="build a host compiler for cross-target tests")
    args = parser.parse_args()
    if bool(args.qemu) != bool(args.sysroot) or (args.host_cc and not args.qemu):
        parser.error("--qemu and --sysroot are required together; --host-cc also requires them")
    if bool(args.host_cc) != bool(args.host_clang):
        parser.error("--host-cc and --host-clang must be supplied together")
    cc, clang = args.cc.resolve(), args.clang.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-linux-arm64-") as directory:
        root = Path(directory)
        temporary = root / "temp"
        temporary.mkdir()
        if args.sysroot:
            cross_clang = root / "clang-aarch64"
            cross_clang.write_text(
                "#!/bin/sh\n"
                f"exec {shlex.quote(str(clang))} --target=aarch64-linux-gnu "
                f"--sysroot={shlex.quote(str(args.sysroot.resolve()))} -fuse-ld=lld \"$@\"\n",
                encoding="utf-8")
            cross_clang.chmod(0o755)
            backend = cross_clang
        else:
            backend = clang
        env = dict(os.environ, MEO_CLANG=str(backend), TMPDIR=str(temporary))
        compiler = root / "meo"
        guest = [args.qemu.resolve(), "-L", args.sysroot.resolve()] if args.qemu else []
        compiler_guest = [] if args.host_cc else guest
        target = ["--target", "linux-arm64"] if args.host_cc else []

        def run(*command, status=0, contains=None, environment=env, clean=False, cwd=root):
            result = subprocess.run([str(x) for x in command], cwd=cwd, env=environment,
                                    capture_output=True, text=True, timeout=120)
            output = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in output):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{output}")
            if clean and list(temporary.iterdir()):
                raise RuntimeError(f"Temporary files left behind: {list(temporary.iterdir())}")
            return result

        build_clang = args.host_clang.resolve() if args.host_clang else backend
        run(sys.executable, ROOT / "scripts" / "build.py", "--clang", build_clang, "--output", compiler)
        source, header = root / "program.meo", root / "api.h"
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }\n', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")
        provider = root / "provider.c"
        provider.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a + b; }\n",
                            encoding="utf-8")
        obj, archive, shared = root / "provider.o", root / "provider.a", root / "libprovider.so"
        run(cc, "-c", provider, "-o", obj)
        run("ar", "rcs", archive, obj)
        run(cc, "-shared", "-fPIC", "-Wl,-soname,libprovider.so", provider, "-o", shared)
        executable = root / "program"
        command = [*compiler_guest, compiler, *target, "--c-header", header, "--native-lib"]
        run(*command, archive, source, clean=True)
        if run(*guest, executable).stdout.strip() != "3":
            raise RuntimeError("ARM64 static provider returned the wrong result")
        run(*command, shared, source, clean=True)
        def run_shared(preload=None, program=executable):
            variables = {"LD_LIBRARY_PATH": str(root)}
            if preload:
                variables["LD_PRELOAD"] = str(preload)
            if guest:
                options = [part for key, value in variables.items() for part in ("-E", f"{key}={value}")]
                return run(*guest, *options, program)
            return run(program, environment=dict(env, **variables))

        if run_shared().stdout.strip() != "3":
            raise RuntimeError("ARM64 shared provider returned the wrong result")
        override = root / "override.c"
        override.write_text("long add(long a, long b) { return 99; }\n", encoding="utf-8")
        preload = root / "override.so"
        run(cc, "-shared", "-fPIC", override, "-o", preload)
        if run_shared(preload).stdout.strip() != "99":
            raise RuntimeError("ARM64 shared-provider interposition failed")

        original = archive.read_bytes()
        offset = original.find(b"\x7fELF")
        if offset < 0:
            raise RuntimeError("Archive fixture does not contain an ELF object")
        wrong = bytearray(original)
        wrong[offset + 18:offset + 20] = b"\x3e\x00"
        bad_archive = root / "wrong-architecture.a"
        bad_archive.write_bytes(wrong)
        bad_shared = root / "wrong-architecture.so"
        wrong = bytearray(shared.read_bytes())
        wrong[18:20] = b"\x3e\x00"
        bad_shared.write_bytes(wrong)
        malformed = root / "malformed.a"
        malformed.write_bytes(original[:-1])
        executable.write_bytes(b"preserved")
        for invalid in (bad_archive, bad_shared, malformed):
            run(*command, invalid, source, status=1, clean=True)
            if executable.read_bytes() != b"preserved":
                raise RuntimeError(f"Rejected provider {invalid.name} replaced the executable")
        mutation = root / "mutate-relocation.py"
        mutation.write_text(
            "from pathlib import Path\nimport struct, sys\n"
            "path = Path(sys.argv[1]); data = bytearray(path.read_bytes())\n"
            "table = struct.unpack_from('<Q', data, 40)[0]\n"
            "stride, count = struct.unpack_from('<HH', data, 58)\n"
            "for i in range(count):\n"
            "    section = table + i * stride\n"
            "    if struct.unpack_from('<I', data, section + 4)[0] != 4: continue\n"
            "    offset, size = struct.unpack_from('<QQ', data, section + 24)\n"
            "    for pos in range(offset, offset + size, 24):\n"
            "        info = struct.unpack_from('<Q', data, pos + 8)[0]\n"
            "        if info & 0xffffffff == 1027:\n"
            "            struct.pack_into('<Q', data, pos + 8, (info & ~0xffffffff) | 0xfeed)\n"
            "            path.write_bytes(data); sys.exit(0)\n"
            "sys.exit('missing ARM64 relative relocation')\n", encoding="utf-8")
        corrupt_backend = root / "corrupt-relocation"
        corrupt_backend.write_text(
            "#!/bin/sh\nprevious=; output=; final=\n"
            "for arg in \"$@\"; do\n"
            "  if [ \"$previous\" = -o ]; then output=$arg; fi\n"
            "  if [ \"$arg\" = -lm ]; then final=yes; fi\n"
            "  previous=$arg\n"
            "done\n"
            "\"$MEO_REAL_BACKEND\" \"$@\" || exit $?\n"
            "if [ \"$final\" = yes ]; then python3 \"$MEO_MUTATION\" \"$output\"; fi\n",
            encoding="utf-8")
        corrupt_backend.chmod(0o755)
        run(*command, archive, source, status=1, contains="could not verify native symbol providers",
            environment=dict(env, MEO_CLANG=str(corrupt_backend), MEO_REAL_BACKEND=str(backend),
                             MEO_MUTATION=str(mutation)), clean=True)
        if executable.read_bytes() != b"preserved":
            raise RuntimeError("Invalid ARM64 relocation replaced the executable")
        start = root / "start.c"
        start.write_text("__attribute__((weak)) void _start(void) {}\n", encoding="utf-8")
        run(cc, "-c", start, "-o", root / "start.o")
        run("ar", "rcs", root / "start.a", root / "start.o")
        source.write_text('extern "C" void _start(); void main() { unsafe { _start(); } }\n', encoding="utf-8")
        header.write_text("void _start(void);\n", encoding="utf-8")
        run(*command, root / "start.a", source, status=1,
            contains="could not verify native symbol providers", clean=True)
        if executable.read_bytes() != b"preserved":
            raise RuntimeError("ARM64 static-provider collision replaced the executable")
        builtin = root / "builtin.c"
        builtin.write_text('double native_cos(double x) __asm__("__builtin_cos");\n'
                           'double native_cos(double x) { (void)x; return 74.0; }\n', encoding="utf-8")
        run(cc, "-c", builtin, "-o", root / "builtin.o")
        run("ar", "rcs", root / "builtin.a", root / "builtin.o")
        source.write_text('import std.console { print }; extern "C" float64 __builtin_cos(float64 xValue); '
                          'void main() { unsafe { print(__builtin_cos(0.25)); } }\n', encoding="utf-8")
        header.write_text("double __builtin_cos(double);\n", encoding="utf-8")
        run(*command, root / "builtin.a", source, clean=True)
        if float(run(*guest, executable).stdout.strip()) != 74.0:
            raise RuntimeError("ARM64 builtin wrapper did not use the supplied provider")

        plain = root / "plain.meo"
        plain.write_text("import std.console { print }; void main() { print(42); }\n", encoding="utf-8")
        run(*compiler_guest, compiler, *target, plain, clean=True)
        if run(*guest, root / "plain").stdout.strip() != "42":
            raise RuntimeError("ARM64 source build returned the wrong result")
        wrong_image = bytearray(20)
        wrong_image[:6] = b"\x7fELF\x02\x01"
        wrong_image[16:20] = b"\x02\x00\x3e\x00"
        (root / "wrong-image").write_bytes(wrong_image)
        fake_backend = root / "wrong-backend"
        fake_backend.write_text("#!/bin/sh\nwhile [ \"$#\" -gt 0 ]; do\n"
                                "  if [ \"$1\" = -o ]; then\n"
                                f"    cp {shlex.quote(str(root / 'wrong-image'))} \"$2\"\n"
                                "    exit $?\n  fi\n  shift\ndone\nexit 1\n", encoding="utf-8")
        fake_backend.chmod(0o755)
        (root / "plain").write_bytes(b"preserved")
        if args.host_cc:
            run(compiler, *target, plain, status=1, contains="did not produce a Linux ARM64 executable",
                environment=dict(env, MEO_CLANG=str(args.host_cc.resolve())), clean=True)
            run(compiler, "--target", "linux-x86_64", plain, status=1,
                contains="did not produce a Linux x86-64 executable", clean=True)
            if (root / "plain").read_bytes() != b"preserved":
                raise RuntimeError("Mismatched cross backend replaced the executable")
        run(*compiler_guest, compiler, *target, plain, status=1, contains="did not produce a Linux ARM64 executable",
            environment=dict(env, MEO_CLANG=str(fake_backend)), clean=True)
        if (root / "plain").read_bytes() != b"preserved":
            raise RuntimeError("Wrong-architecture backend replaced the executable")
        package = root / "app"
        (package / "src" / "app").mkdir(parents=True)
        (package / "meo.toml").write_text("[package]\nname = 'app'\nkind = 'application'\n", encoding="utf-8")
        (package / "src" / "app" / "main.meo").write_text(
            "module app; import std.console { print }; void main() { print(42); }\n", encoding="utf-8")
        run(*compiler_guest, compiler, "build", *target, cwd=package, clean=True)
        if run(*guest, package / "build" / "app").stdout.strip() != "42":
            raise RuntimeError("ARM64 package build returned the wrong result")
        (package / "api.h").write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n",
                                       encoding="utf-8")
        (package / "src" / "app" / "main.meo").write_text(
            'module app; import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
            'void main() { unsafe { print(add(1, 2)); } }\n', encoding="utf-8")
        for library in (archive, shared):
            shutil.copyfile(library, package / library.name)
            (package / "meo.toml").write_text(
                "[package]\nname = 'app'\nkind = 'application'\n"
                f"[native]\nheaders = ['api.h']\nlibraries = ['{library.name}']\n", encoding="utf-8")
            run(*compiler_guest, compiler, "build", *target, cwd=package, clean=True)
            if run_shared(program=package / "build" / "app").stdout.strip() != "3":
                raise RuntimeError(f"ARM64 package provider {library.name} returned the wrong result")

        probe = root / "archive-probe"
        run(cc, "-std=c99", "-I", ROOT / "driver", "-o", probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_archive_probe.c")
        succeeded, definitions, attempts, *_ = map(int, run(*guest, probe, archive, "add", "archive", 0).stdout.split())
        if not succeeded or definitions != 1 or not attempts:
            raise RuntimeError("ARM64 archive allocation probe did not exercise a successful inspection")
        for failure in range(1, attempts + 1):
            if int(run(*guest, probe, archive, "add", "archive", failure).stdout.split()[0]):
                raise RuntimeError(f"ARM64 archive allocation failure {failure} was not propagated")
        driver = ROOT / "driver"
        library_probe = root / "library-probe"
        run(cc, "-std=c99", "-I", driver, "-o", library_probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_library_probe.c",
            driver / "target" / "linux.c",
            driver / "native" / "elf64" / "native_linux_origin.c",
            driver / "native" / "elf64" / "native_header_object.c")
        succeeded, library_attempts = map(int, run(*guest, library_probe, archive, 0, "none").stdout.split())
        if not succeeded or not library_attempts:
            raise RuntimeError("ARM64 provider allocation probe did not exercise a successful inspection")
        for failure in range(1, library_attempts + 1):
            if int(run(*guest, library_probe, archive, failure, "none").stdout.split()[0]):
                raise RuntimeError(f"ARM64 provider allocation failure {failure} was not propagated")
        for failure in ("open", "fstat", "read", "eof", "close"):
            if int(run(*guest, library_probe, archive, 0, failure).stdout.split()[0]):
                raise RuntimeError(f"ARM64 provider {failure} failure was not propagated")
        caller = root / "caller.c"
        caller.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n"
                          "int main(void) { return add(21, 21) != 42; }\n", encoding="utf-8")
        linked, link_probe = root / "linked", root / "link-failure-probe"
        run(cc, "-std=c99", "-I", driver, "-o", link_probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_link_failure_probe.c",
            driver / "native" / "elf64" / "native_linux_origin.c",
            driver / "host" / "linux" / "native_linux_libraries.c",
            driver / "native" / "elf64" / "native_linux_shared.c",
            driver / "common" / "native_symbols.c", driver / "native" / "archive" / "native_archive.c",
            driver / "native" / "elf64" / "native_elf_object.c",
            driver / "toolchain" / "clang_linux.c", driver / "target" / "linux.c",
            driver / "native" / "elf64" / "native_header_object.c")
        counts = list(map(int, run(*guest, link_probe, caller, archive, linked, "none", 0, clean=True).stdout.split()))
        if len(counts) != 7 or counts[0] != 1 or not all(counts[1:]):
            raise RuntimeError(f"ARM64 link failure probe did not exercise its paths: {counts}")
        for kind, count in zip(("allocation", "open", "close", "read", "fork", "wait"), counts[1:]):
            for attempt in range(1, count + 1):
                result = run(*guest, link_probe, caller, archive, linked, kind, attempt, clean=True)
                if int(result.stdout.split()[0]) or not result.stderr:
                    raise RuntimeError(f"ARM64 link {kind} failure {attempt} was not propagated")
        runtime_cases = json.loads((ROOT / "tests" / "runtime/cases/runtime_cases.json").read_text(encoding="utf-8"))
        selected = {"object_casts", "exception_cleanup", "weak_maps", "embedded_identity_collections"}
        cases = [case for case in runtime_cases if case["Name"] in selected]
        if len(cases) != len(selected):
            raise RuntimeError("Missing ARM64 runtime regression case")
        runtime_failures = 0
        for case in cases:
            fixture = TESTS / case["Sources"][0]
            run(*compiler_guest, compiler, *target, "--emit-c", fixture, root / "program.c", clean=True)
            runtime_probe = root / "runtime-probe"
            flags = ["-DMEO_RUNTIME_VALIDATE"] if case.get("RuntimeValidation") else []
            run(cc, "-std=c99", *flags, "-I", root, "-o", runtime_probe,
                ROOT / "tests" / "memory/allocations/providers/allocation_probe.c", "-lm")
            if run(*guest, runtime_probe).stdout.rstrip("\r\n") != case["Output"]:
                raise RuntimeError(f"ARM64 runtime output mismatch for {case['Name']}")
            for failure in range(1, case.get("AllocationLimit", 64) + 1):
                result = subprocess.run([str(x) for x in [*guest, runtime_probe, failure]], cwd=root, env=env,
                                        capture_output=True, text=True, timeout=120)
                if result.returncode == 0 and result.stdout.rstrip("\r\n") == case["Output"]:
                    runtime_failures += failure - 1
                    break
                if result.returncode != 1 or not ALLOCATION_FAILURE.search(result.stdout + result.stderr):
                    raise RuntimeError(f"ARM64 runtime allocation failure {failure} in {case['Name']}: "
                                       f"{result.returncode}\n{result.stdout}{result.stderr}")
            else:
                raise RuntimeError(f"ARM64 runtime allocation sweep exceeded its limit for {case['Name']}")
        print(f"PASS Linux ARM64 {'cross-target' if args.host_cc else 'QEMU' if guest else 'native'} source, packages, providers, interposition and "
              f"{attempts + library_attempts + counts[1] + runtime_failures} allocation failures")


if __name__ == "__main__":
    main()
