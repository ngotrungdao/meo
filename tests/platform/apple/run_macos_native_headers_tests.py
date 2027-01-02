#!/usr/bin/env python3
"""Verify macOS native headers, static providers and dynamic bindings."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import ctypes
import os
import platform
import signal
import struct
import subprocess
import sys
import tempfile
import time


ROOT = TESTS.parent

from tests.interop.providers.native_struct_tests import DECLARATIONS, HEADER, PROVIDER, BRIDGE


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--reference-cc", type=Path, required=True)
    parser.add_argument("--archive-only", action="store_true",
                        help="Stop after checking production source builds with archives")
    parser.add_argument("--lld", type=Path, help="ld64.lld to test streamed witness archives")
    args = parser.parse_args()
    compiler, cc, clang = args.compiler.resolve(), args.cc.resolve(), args.reference_cc.resolve()
    unsafe = "--allow-unsafe-macos-native-snapshots"
    with tempfile.TemporaryDirectory(prefix="meo-macos-native-", dir="/tmp") as directory:
        root = Path(directory)
        tmp = root / "temporary files"
        headers = root / "headers café;$(touch injected)"
        project = root / "project café;$(touch injected)"
        tmp.mkdir()
        headers.mkdir()
        project.mkdir()
        header, source, generated = headers / "api.h", project / "program.meo", root / "program.c"
        executable = source.with_suffix("")
        env = dict(os.environ, MEO_CLANG=str(clang), TMPDIR=str(tmp))
        env.pop("MEO_TEST_FAKE_COMPILER", None)

        def run(*command, status=0, contains=None, environment=env):
            result = subprocess.run([str(x) for x in command], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{command}: exit {result.returncode}\n{text}")
            if list(tmp.iterdir()):
                raise RuntimeError(f"Header validation left temporary files: {list(tmp.iterdir())}")
            return result

        def check_interrupted(command, ready, signum, label):
            process = subprocess.Popen([str(value) for value in command], cwd=root, env=env,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
            try:
                deadline = time.monotonic() + 10
                while not ready.exists() and process.poll() is None and time.monotonic() < deadline:
                    time.sleep(0.01)
                if not ready.exists():
                    raise RuntimeError(f"{label} backend did not start")
                backend_pid = int(ready.read_text(encoding="utf-8").strip())
                process.send_signal(signum)
                stdout, stderr = process.communicate(timeout=10)
                if process.returncode:
                    raise RuntimeError(f"Interrupted {label} leaked resources\n{stdout}{stderr}")
                try:
                    os.kill(backend_pid, 0)
                except ProcessLookupError:
                    pass
                else:
                    raise RuntimeError(f"Interrupted {label} left its backend running")
            finally:
                if process.poll() is None:
                    process.kill()
                    process.communicate()

        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);", encoding="utf-8")
        provider_source = root / "scalar.c"
        provider_source.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n",
                                   encoding="utf-8")
        object_file, archive = root / "scalar.o", root / "scalar.a"
        run(clang, "-std=c99", "-c", provider_source, "-o", object_file)
        run("ar", "rcs", archive, object_file)
        generated.write_text("preserved", encoding="utf-8")
        for options in ([], [unsafe]):
            result = run(compiler, *options, "--c-header", header, "--native-lib", archive, source)
            if options and "unsafe native snapshots have been removed" not in result.stderr:
                raise RuntimeError("Retired unsafe flag did not warn for a static provider")
            if run(executable).stdout != "3\n" or generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("Static archive produced incorrect output or changed unrelated C")

        # A successful kernel PID is positive. Only the selected archive
        # can produce our sentinel, even though libSystem also exports getpid.
        system_source, system_header = root / "system-shadow.meo", root / "system-shadow.h"
        system_provider, system_object = root / "system-shadow.c", root / "system-shadow.o"
        system_archive, system_output = root / "system-shadow.a", root / "system-shadow"
        system_generated = root / "system-shadow-generated.c"
        system_source.write_text('import std.console { print }; extern "C" c_int getpid(); '
                                 'void main() { unsafe { print(getpid()); } }', encoding="utf-8")
        system_header.write_text("#include <sys/types.h>\n#include <unistd.h>\n", encoding="utf-8")
        system_provider.write_text("int getpid(void) { return -1; }\n", encoding="utf-8")
        run(clang, "-c", system_provider, "-o", system_object)
        run("ar", "rcs", system_archive, system_object)
        run(compiler, "--emit-c", "--c-header", system_header, "--native-lib", system_archive,
            system_source, system_generated)
        run(compiler, "--c-header", system_header, "--native-lib", system_archive, system_source)
        if run(system_output).stdout != "-1\n":
            raise RuntimeError("getpid did not resolve to the declared static provider")

        universal_archive = root / "universal.a"
        other_object, other_archive = root / "scalar-other.o", root / "scalar-other.a"
        other_cpu = "x86_64" if platform.machine().lower() == "arm64" else "arm64"
        run(clang, "-target", f"{other_cpu}-apple-macos11", "-std=c99", "-c", provider_source, "-o", other_object)
        run("ar", "rcs", other_archive, other_object)
        run("/usr/bin/lipo", "-create", archive, other_archive, "-output", universal_archive)
        run(compiler, "--c-header", header, "--native-lib", universal_archive, source)
        if run(executable).stdout != "3\n":
            raise RuntimeError("Incorrect host slice in universal static archive")
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", universal_archive, source, generated)
        previous_binary, previous_generated = executable.read_bytes(), generated.read_bytes()
        # Standalone members resolve relative to the explicit archive.
        from tests.interop.projects.native_thin_fixture import thin_archive
        external = root / "external.a"
        external.write_bytes(thin_archive([(object_file.name, object_file.read_bytes())], symbols=[b"_add"]))
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", external, source, generated)
        run(compiler, "--c-header", header, "--native-lib", external, source)
        if run(executable).stdout != "3\n":
            raise RuntimeError("Incorrect standalone thin member")
        previous_binary, previous_generated = executable.read_bytes(), generated.read_bytes()
        external.write_bytes(thin_archive([("../" + object_file.name, object_file.read_bytes())],
                                          symbols=[b"_add"]))
        for options in (["--emit-c"], []):
            run(compiler, *options, "--c-header", header, "--native-lib", external, source,
                *([generated] if options else []), status=1, contains="invalid thin archive")
            if executable.read_bytes() != previous_binary or generated.read_bytes() != previous_generated:
                raise RuntimeError("Standalone thin input changed previous output")
            run(compiler, *options, "--c-header", header, "--native-lib", other_archive, source,
                *([generated] if options else []), status=1,
                contains="malformed, unsupported, or incompatible macOS static archive")
            if executable.read_bytes() != previous_binary or generated.read_bytes() != previous_generated:
                raise RuntimeError("Rejected foreign archive changed previous output")
        print("PASS macOS standalone archive, system symbol, universal slice, standalone thin and incompatible CPU rollback",
              flush=True)
        if args.archive_only:
            return

        driver = ROOT / "driver"
        probe = root / "header-object-probe"
        run(cc, "-std=c99", "-o", probe,
            ROOT / "tests" / "platform/apple/providers/macos_native_header_object_probe.c",
            driver / "native" / "macho64" / "native_macho_dylib.c",
            driver / "common" / "native_symbols.c")
        object_source, header_object = root / "header-object.c", root / "header-object.o"
        cpu = "0x0100000c"
        for declaration, status in (
            ("int add(int, int);", 0),
            ("static int add(int a, int b) { return a+b; }", 1),
            ("int add(int a, int b) { return a+b; }", 1),
        ):
            object_source.write_text(declaration + "\nvoid *reference = (void *)&add;\n",
                                     encoding="utf-8")
            run(clang, "-target", "arm64-apple-macos11", "-c", object_source, "-o", header_object)
            run(probe, header_object, cpu, status=status)
        object_source.write_text("int add(int, int);\nvoid *reference = (void *)&add;\n",
                                 encoding="utf-8")
        run(clang, "-target", "arm64-apple-macos11", "-c", object_source, "-o", header_object)
        run(probe, header_object, "0x01000007", status=1)
        header_object.write_bytes(header_object.read_bytes()[:32])
        run(probe, header_object, cpu, status=1)

        command = [compiler, "--emit-c", "--c-header", header, source, generated]
        for declaration in (
            "#include <stdint.h>",
            "#include <stdint.h>\ndouble add(int64_t, int64_t);",
            "#include <stdint.h>\nint64_t add(int64_t, double);",
            "#include <stdint.h>\nint64_t add(int64_t);",
            "#include <stdint.h>\nint64_t add(int64_t, ...);",
            "#include <stdint.h>\nint64_t add();",
            "#include <stdint.h>\nextern int64_t add;",
            "#include <stdint.h>\nstatic int64_t add(int64_t, int64_t);",
            "#include <stdint.h>\nstatic inline int64_t add(int64_t a, int64_t b) { return a+b; }",
            "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }",
            "#include <stdint.h>\n#define add(a,b) ((a)+(b))",
        ):
            header.write_text(declaration, encoding="utf-8")
            generated.write_text("preserved", encoding="utf-8")
            run(*command, status=1, contains="C header")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("Invalid header replaced generated output")
        run(compiler, "--emit-c", source, generated, status=1, contains="require at least one --c-header")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);", encoding="utf-8")
        run(*command)
        other = headers / "extra.h"
        other.write_text("#include <stdint.h>\n", encoding="utf-8")
        header.write_text('#include "extra.h"\nint64_t add(int64_t, int64_t);', encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", header, "--c-header", other, source, generated)
        providers = [headers / "clang-provider.dylib", root / "helper-provider.dylib"]
        run(clang, "-std=c99", "-dynamiclib", "-o", providers[0], provider_source)
        run(cc, "-std=c99", "-dynamiclib", "-o", providers[1], provider_source)
        run(compiler, "--c-header", header, "--native-lib", providers[0], source)
        if run(executable).stdout != "3\n":
            raise RuntimeError("Deferred native source build produced incorrect output")
        previous_binary = executable.read_bytes()
        previous_generated = source.with_suffix(".c").read_bytes()
        for options in ([], [unsafe]):
            run(compiler, "--require-pinned-native-libraries", *options, "--c-header", header,
                "--native-lib", providers[0], source, status=1,
                contains="macOS runtime identity pinning for native libraries is not available")
            if executable.read_bytes() != previous_binary or source.with_suffix(".c").read_bytes() != previous_generated:
                raise RuntimeError("Rejected runtime identity requirement changed previous output")
        original_native_source = source.read_text(encoding="utf-8")
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); void main() { print(5); }',
                          encoding="utf-8")
        run(compiler, "--require-pinned-native-libraries", "--c-header", header,
            "--native-lib", providers[0], source, status=1,
            contains="macOS runtime identity pinning for native libraries is not available")
        if executable.read_bytes() != previous_binary or source.with_suffix(".c").read_bytes() != previous_generated:
            raise RuntimeError("Unused native provider bypassed the runtime identity requirement")
        source.write_text(original_native_source, encoding="utf-8")
        for library in providers:
            run(compiler, "--emit-c", "--c-header", header, "--native-lib", library, source, generated)
            run(compiler, unsafe, "--c-header", header, "--native-lib", library, source)
            if run(executable).stdout != "3\n":
                raise RuntimeError("Native scalar source build produced incorrect output")
        witness_probe = root / "macho-witness-probe"
        run(cc, "-std=c99", "-I", driver, "-o", witness_probe,
            ROOT / "tests" / "platform/apple/providers/macos_macho_witness_probe.c",
            driver / "native" / "macho64" / "native_macho_archive.c",
            driver / "common" / "native_symbols.c")
        witness_source, witness_object = root / "witness.c", root / "witness.o"
        witness_source.write_text(
            "extern int helper(void); int native_value(void) { return helper()+7; }\n"
            "int other_value(void) { return helper()+6; }\n", encoding="utf-8")
        run(clang, "-c", witness_source, "-o", witness_object)
        host_cpu = "0x0100000c" if platform.machine().lower() == "arm64" else "0x01000007"
        reference_source, reference_object = root / "references.c", root / "references.o"
        reference_source.write_text(
            "extern int reference_strong(void);\n"
            "extern int reference_weak(void) __attribute__((weak_import));\n"
            "int reference_common; int reference_definition(void) { return 1; }\n"
            "int reference_user(void) { return reference_strong() + "
            "(reference_weak ? reference_weak() : 0); }\n", encoding="utf-8")
        run(clang, "-fcommon", "-c", reference_source, "-o", reference_object)
        reference_names = ("reference_strong", "reference_weak", "reference_definition",
                           "reference_common", "reference_missing")
        if run(witness_probe, "--references", reference_object, host_cpu,
               *reference_names).stdout != "17 18 24 24 16":
            raise RuntimeError("Mach-O object references were classified incorrectly")
        cross_object = root / "references-cross.o"
        cross_target, cross_cpu = (("x86_64-apple-macos11", "0x01000007")
                                   if host_cpu == "0x0100000c"
                                   else ("arm64-apple-macos11", "0x0100000c"))
        run(clang, "-target", cross_target, "-fcommon", "-c", reference_source, "-o", cross_object)
        if run(witness_probe, "--references", cross_object, cross_cpu,
               *reference_names).stdout != "17 18 24 24 16":
            raise RuntimeError("Cross-architecture Mach-O references were classified incorrectly")
        cross_archive = root / "references-cross.a"
        run("ar", "rcs", cross_archive, cross_object)
        if run(witness_probe, "--provider-references", cross_archive, cross_cpu, "reference_user",
               "reference_strong", "reference_weak").stdout != "17 18":
            raise RuntimeError("Cross-architecture provider references were classified incorrectly")
        cross_named = root / "references-cross-named.a"
        run(witness_probe, "--name-members", cross_archive, cross_named, cross_cpu)
        if run(witness_probe, "--provider-references", cross_named, cross_cpu, "reference_user",
               "reference_strong", "reference_weak").stdout != "17 18":
            raise RuntimeError("Naming cross-architecture members changed provider references")
        reference_archive = root / "references.a"
        run("ar", "rcs", reference_archive, witness_object, reference_object)
        if run(witness_probe, "--references", reference_archive, host_cpu,
               "reference_weak", "helper", "native_value").stdout != "18 17 24":
            raise RuntimeError("Mach-O archive references did not include every member")
        for provider, expected in (("native_value", "17 16 16"),
                                   ("reference_user", "16 17 18")):
            if run(witness_probe, "--provider-references", reference_archive, host_cpu, provider,
                   "helper", "reference_strong", "reference_weak").stdout != expected:
                raise RuntimeError("Provider reference query included the wrong archive members")
        if run(witness_probe, "--provider-references", reference_archive, host_cpu, "missing",
               "helper", "reference_strong", status=1).stdout != "16 16":
            raise RuntimeError("Missing provider modified reference flags")
        duplicate_source, duplicate_object = root / "duplicate-provider.c", root / "duplicate-provider.o"
        duplicate_source.write_text("int native_value(void) { return 0; }\n", encoding="utf-8")
        run(clang, "-c", duplicate_source, "-o", duplicate_object)
        duplicate_archive = root / "duplicate-provider.a"
        run("ar", "rcs", duplicate_archive, witness_object, duplicate_object)
        if run(witness_probe, "--provider-references", duplicate_archive, host_cpu, "native_value",
               "helper", status=1).stdout != "16":
            raise RuntimeError("Ambiguous provider modified reference flags")
        run(witness_probe, "--provider-references", reference_object, host_cpu, "reference_user",
            "reference_strong", status=1)
        bad_reference = root / "references-malformed.o"
        image = bytearray(reference_object.read_bytes())
        position = 32
        symtab = None
        for _ in range(struct.unpack_from("<I", image, 16)[0]):
            kind, length = struct.unpack_from("<II", image, position)
            if kind == 2:
                symtab = struct.unpack_from("<IIII", image, position + 8)
                break
            position += length
        if symtab is None:
            raise RuntimeError("Reference test object has no symbol table")
        offset, count, strings, string_size = symtab
        entries = {}
        for i in range(count):
            entry = offset + i * 16
            name_offset = struct.unpack_from("<I", image, entry)[0]
            name = bytes(image[strings + name_offset:]).split(b"\0", 1)[0].decode()
            entries[name] = entry
        alias = bytearray(image)
        alias_entry, target_entry = entries["_reference_strong"], entries["_reference_weak"]
        alias[alias_entry + 4] = 0x0b
        struct.pack_into("<Q", alias, alias_entry + 8, struct.unpack_from("<I", alias, target_entry)[0])
        bad_reference.write_bytes(alias)
        if run(witness_probe, "--references", bad_reference, host_cpu,
               "reference_strong", "reference_weak").stdout != "28 22":
            raise RuntimeError("Mach-O indirect alias references were classified incorrectly")
        struct.pack_into("<Q", alias, alias_entry + 8, string_size)
        bad_reference.write_bytes(alias)
        if run(witness_probe, "--references", bad_reference, host_cpu,
               *reference_names, status=1).stdout != "16 16 16 16 16":
            raise RuntimeError("Malformed Mach-O reference modified output flags")
        archive_image = bytearray(reference_archive.read_bytes())
        member_offset = archive_image.find(image)
        if member_offset < 0:
            raise RuntimeError("Reference archive member not found")
        archive_image[member_offset:member_offset + len(alias)] = alias
        bad_archive = root / "references-malformed.a"
        bad_archive.write_bytes(archive_image)
        if run(witness_probe, "--references", bad_archive, host_cpu,
               "helper", *reference_names, status=1).stdout != "16 16 16 16 16 16":
            raise RuntimeError("Malformed Mach-O archive modified output flags")
        if run(witness_probe, "--provider-references", bad_archive, host_cpu, "reference_user",
               *reference_names, status=1).stdout != "16 16 16 16 16":
            raise RuntimeError("Malformed provider member modified reference flags")
        run(witness_probe, "--references", reference_object,
            "0x01000007" if host_cpu == "0x0100000c" else "0x0100000c",
            *reference_names, status=1)
        marked, twice = root / "marked.o", root / "marked-twice.o"
        run(witness_probe, witness_object, marked, "native_value", "meo_witness_0", host_cpu)
        run(witness_probe, marked, twice, "other_value", "meo_witness_1", host_cpu)
        witness_archive = root / "witness.a"
        run("ar", "rcs", witness_archive, twice)
        witness_main = root / "witness-main.c"
        witness_main.write_text(
            "int native_value(void); int other_value(void); int helper(void) { return 35; }\n"
            "int test(void) { return native_value() + other_value(); }\n", encoding="utf-8")
        witness_library = root / "witness.dylib"
        run(clang, "-dynamiclib", witness_main, witness_archive, "-Wl,-u,_meo_witness_0",
            "-Wl,-u,_meo_witness_1", "-o", witness_library)
        linked = ctypes.CDLL(str(witness_library))
        if linked.test() != 83 or any(
                ctypes.cast(getattr(linked, provider), ctypes.c_void_p).value !=
                ctypes.cast(getattr(linked, alias), ctypes.c_void_p).value
                for provider, alias in (("native_value", "meo_witness_0"),
                                        ("other_value", "meo_witness_1"))):
            raise RuntimeError("Marked Mach-O object lost a provider or relocation")
        witness_main.write_text(
            "__attribute__((weak)) int native_value(void) { return 99; } "
            "int other_value(void); int helper(void) { return 35; }\n"
            "int test(void) { return native_value() + other_value(); }\n", encoding="utf-8")
        conflict = root / "witness-conflict.dylib"
        run(clang, "-dynamiclib", witness_main, witness_archive, "-Wl,-u,_meo_witness_0",
            "-Wl,-u,_meo_witness_1", "-o", conflict)
        linked_conflict = ctypes.CDLL(str(conflict))
        if linked_conflict.test() != 83 or (
                ctypes.cast(linked_conflict.native_value, ctypes.c_void_p).value !=
                ctypes.cast(linked_conflict.meo_witness_0, ctypes.c_void_p).value):
            raise RuntimeError("Witness did not retain the strong archive provider")
        extra_source, extra_object = root / "witness-extra.c", root / "witness-extra.o"
        extra_source.write_text("extern int helper(void); int third_value(void) { return helper()+8; }\n"
                                "int meo_blocked(void) { return 1; }\n"
                                "__attribute__((used)) static int meo_hidden(void) { return 1; }\n",
                                encoding="utf-8")
        run(clang, "-c", extra_source, "-o", extra_object)
        input_archive, output_archive = root / "witness-input.a", root / "witness-output.a"
        run("ar", "rcs", input_archive, witness_object, extra_object)
        for path in (witness_object, input_archive):
            run(witness_probe, "--check-names", path, host_cpu, "meo_available_0", "meo_available_1")
            for names in (("native_value",), ("helper",), ("meo_available_0", "meo_available_0")):
                run(witness_probe, "--check-names", path, host_cpu, *names, status=1)
        for name in ("meo_hidden", "meo_blocked"):
            run(witness_probe, "--check-names", input_archive, host_cpu, name, status=1)
        run(witness_probe, "--check-names", witness_object,
            "0x01000007" if host_cpu == "0x0100000c" else "0x0100000c", "meo_available_0", status=1)
        snapshot_probe = root / "compile-snapshot-probe"
        run(cc, "-std=c99", "-I", driver, "-o", snapshot_probe,
            ROOT / "tests" / "platform/apple/providers/macos_compile_snapshot_probe.c",
            driver / "native" / "macho64" / "native_macho_archive.c",
            driver / "common" / "native_symbols.c")
        snapshot_source, snapshot_main = root / "snapshot-source.c", root / "snapshot-main.c"
        snapshot_source.write_text(
            "const char snapshot_filler[1048576] = {1}; int native_value(void) { return 42; }\n",
            encoding="utf-8")
        snapshot_main.write_text(
            "int native_value(void); int test(void) { return native_value(); }\n", encoding="utf-8")
        snapshot_library = root / "snapshot.dylib"
        snapshot_linker = f"-fuse-ld={args.lld.absolute()}" if args.lld else "unused"
        snapshot_args = (snapshot_probe, clang, snapshot_source, snapshot_main, snapshot_linker, snapshot_library)
        succeeded, attempts = map(int, run(*snapshot_args, "measure").stdout.split())
        if not succeeded or attempts < 2:
            raise RuntimeError("Object snapshot allocation probe did not exercise growth")
        for mode in ("empty", "partial", "missing", "pipe1", "fork1", "fcntl1", "fcntl2",
                     "fcntl3", "fcntl4", "read1", *(f"alloc{i}" for i in range(1, attempts + 1))):
            run(*snapshot_args, mode)
        for mode, signum in (("interrupt", signal.SIGINT), ("interrupt-term", signal.SIGTERM)):
            ready = root / f"snapshot-backend-ready-{mode}"
            check_interrupted((snapshot_probe, clang, ready, snapshot_main, snapshot_linker, snapshot_library, mode),
                              ready, signum, "object snapshot")
        if args.lld:
            run(*snapshot_args, "link")
            if ctypes.CDLL(str(snapshot_library)).test() != 42:
                raise RuntimeError("Streamed compiled object returned an incorrect result")
        archive_arguments = ("native_value", "meo_archive_0", "other_value", "meo_archive_1",
                             "third_value", "meo_archive_2")
        run(witness_probe, "--archive", input_archive, output_archive, host_cpu, *archive_arguments)
        witness_main.write_text(
            "int native_value(void); int other_value(void); int third_value(void); "
            "int helper(void) { return 35; }\n"
            "int test(void) { return native_value()+other_value()+third_value(); }\n", encoding="utf-8")
        archive_library = root / "witness-archive.dylib"
        run(clang, "-dynamiclib", witness_main, output_archive, "-Wl,-u,_meo_archive_0",
            "-Wl,-u,_meo_archive_1", "-Wl,-u,_meo_archive_2", "-o", archive_library)
        linked_archive = ctypes.CDLL(str(archive_library))
        if linked_archive.test() != 126 or any(
                ctypes.cast(getattr(linked_archive, provider), ctypes.c_void_p).value !=
                ctypes.cast(getattr(linked_archive, alias), ctypes.c_void_p).value
                for provider, alias in zip(archive_arguments[::2], archive_arguments[1::2])):
            raise RuntimeError("Rewritten archive lost a provider, witness, or relocation")
        local_object, local_twice = root / "local-witness.o", root / "local-witness-twice.o"
        run(witness_probe, "--local-object", witness_object, local_object,
            "native_value", "meo_local_0", host_cpu)
        run(witness_probe, "--local-object", local_object, local_twice,
            "other_value", "meo_local_1", host_cpu)
        local_object_archive = root / "local-witness-object.a"
        run("ar", "rcs", local_object_archive, local_twice)
        local_main = root / "local-witness-main.c"
        local_main.write_text(
            "int native_value(void); int other_value(void); int helper(void) { return 35; }\n"
            "int test(void) { return native_value() + other_value(); }\n", encoding="utf-8")
        local_object_library = root / "local-witness-object.dylib"
        run(clang, "-dynamiclib", local_main, local_object_archive,
            "-Wl,-u,_native_value", "-Wl,-u,_other_value", "-o", local_object_library)
        if ctypes.CDLL(str(local_object_library)).test() != 83:
            raise RuntimeError("Local witness marking changed object relocations")
        run(witness_probe, "--verify-local-image", local_object_library, host_cpu, "library",
            "native_value", "meo_local_0", "other_value", "meo_local_1")
        local_archive, local_library = root / "local-witness-archive.a", root / "local-witness-archive.dylib"
        local_arguments = ("native_value", "meo_local_0", "other_value", "meo_local_1",
                           "third_value", "meo_local_2")
        run(witness_probe, "--local-archive", input_archive, local_archive, host_cpu, *local_arguments)
        run(witness_probe, "--check-names", local_archive, host_cpu, "meo_local_0", status=1)
        run(clang, "-dynamiclib", witness_main, local_archive, "-Wl,-dead_strip",
            "-Wl,-u,_native_value", "-Wl,-u,_other_value", "-Wl,-u,_third_value", "-o", local_library)
        if ctypes.CDLL(str(local_library)).test() != 126:
            raise RuntimeError("Local witness archive changed provider calls")
        run(witness_probe, "--verify-local-image", local_library, host_cpu, "library", *local_arguments)
        competing_source, competing_library = root / "local-competing.c", root / "local-competing.dylib"
        competing_source.write_text(
            "int native_value(void) { return 9; } int test(void) { return native_value(); }\n",
            encoding="utf-8")
        run(clang, "-dynamiclib", competing_source, local_archive, "-Wl,-u,_native_value",
            "-o", competing_library)
        run(witness_probe, "--verify-local-image", competing_library, host_cpu, "library",
            "native_value", "meo_local_0", status=1)
        collision_source, collision_object = root / "local-collision.s", root / "local-collision.o"
        collision_source.write_text(
            ".text\n.globl _collision_function\n_collision_function:\n_meo_local_0:\n ret\n",
            encoding="utf-8")
        run(clang, "-c", collision_source, "-o", collision_object)
        collision_library = root / "local-collision.dylib"
        run(clang, "-dynamiclib", witness_main, local_archive, collision_object,
            "-Wl,-u,_native_value", "-Wl,-u,_other_value", "-Wl,-u,_third_value", "-o", collision_library)
        run(witness_probe, "--verify-local-image", collision_library, host_cpu, "library",
            *local_arguments, status=1)
        stripped_library = root / "local-stripped.dylib"
        run(clang, "-dynamiclib", witness_main, local_archive, "-Wl,-x",
            "-Wl,-u,_native_value", "-Wl,-u,_other_value", "-Wl,-u,_third_value", "-o", stripped_library)
        run(witness_probe, "--verify-local-image", stripped_library, host_cpu, "library",
            *local_arguments, status=1)
        rejected_local = root / "local-rejected.a"
        rejected_local.write_bytes(b"preserved")
        run(witness_probe, "--local-archive", input_archive, rejected_local, host_cpu,
            "native_value", "meo_hidden", status=1)
        if rejected_local.read_bytes() != b"preserved":
            raise RuntimeError("Rejected local witness archive changed existing output")
        run(witness_probe, "--verify-local-image", archive_library, host_cpu, "library",
            *archive_arguments, status=1)
        verify_arguments = (witness_probe, "--verify-image", archive_library, host_cpu, "library")
        run(*verify_arguments, *archive_arguments)
        run(*verify_arguments, "native_value", "meo_archive_1", status=1)
        run(*verify_arguments, "native_value", "missing_witness", status=1)
        run(*verify_arguments, "native_value", "meo_archive_0",
            "native_value", "meo_archive_2", status=1)
        run(witness_probe, "--verify-image", archive_library, host_cpu, "executable",
            *archive_arguments, status=1)
        export_list = root / "witness-exports.txt"
        export_list.write_text("_test\n", encoding="utf-8")
        local_hidden_library = root / "local-witness-hidden.dylib"
        run(clang, "-dynamiclib", witness_main, local_archive, "-Wl,-u,_native_value",
            "-Wl,-u,_other_value", "-Wl,-u,_third_value",
            "-Wl,-exported_symbols_list," + str(export_list), "-o", local_hidden_library)
        run(witness_probe, "--verify-local-image", local_hidden_library, host_cpu, "library", *local_arguments)
        hidden_library = root / "witness-hidden.dylib"
        run(clang, "-dynamiclib", witness_main, output_archive, "-Wl,-u,_meo_archive_0",
            "-Wl,-u,_meo_archive_1", "-Wl,-u,_meo_archive_2",
            "-Wl,-exported_symbols_list," + str(export_list), "-o", hidden_library)
        run(witness_probe, "--verify-image", hidden_library, host_cpu, "library", *archive_arguments)
        dynamic_source, dynamic_library = root / "witness-dynamic.c", root / "witness-dynamic.dylib"
        dynamic_source.write_text("int dynamic_value(void) { return 11; }\n", encoding="utf-8")
        run(clang, "-dynamiclib", dynamic_source, "-o", dynamic_library)
        mixed_source, mixed_library = root / "witness-mixed.c", root / "witness-mixed.dylib"
        mixed_source.write_text(
            "int native_value(void); int dynamic_value(void); int helper(void) { return 35; }\n"
            "int test(void) { return native_value() + dynamic_value(); }\n", encoding="utf-8")
        run(clang, "-dynamiclib", mixed_source, output_archive, dynamic_library,
            "-Wl,-u,_meo_archive_0", "-o", mixed_library)
        if ctypes.CDLL(str(mixed_library)).test() != 53:
            raise RuntimeError("Mixed witness probe returned the wrong result")
        run(witness_probe, "--verify-image", mixed_library, host_cpu, "library",
            "native_value", "meo_archive_0")
        damaged_image = root / "witness-damaged.dylib"
        original_image = archive_library.read_bytes()
        command_position = 32
        image_symtab = image_symtab_command = None
        for _ in range(struct.unpack_from("<I", original_image, 16)[0]):
            kind, length = struct.unpack_from("<II", original_image, command_position)
            if kind == 2:
                image_symtab = struct.unpack_from("<IIII", original_image, command_position + 8)
                image_symtab_command = command_position
            command_position += length
        if not image_symtab:
            raise RuntimeError("Linked witness image has no symbol table")
        symoff, nsyms, stroff, strsize = image_symtab
        witness_entry = None
        for i in range(nsyms):
            entry = symoff + i * 16
            name_offset = struct.unpack_from("<I", original_image, entry)[0]
            start = stroff + name_offset
            end = original_image.find(b"\0", start, stroff + strsize)
            if original_image[start:end] == b"_meo_archive_0":
                witness_entry = entry
                break
        if witness_entry is None:
            raise RuntimeError("Linked witness image is missing its witness")
        for offset, value, fmt in ((witness_entry + 8, 0, "<Q"), (witness_entry + 4, 1, "<B"),
                                   (witness_entry + 6, 0x80, "<H"), (witness_entry, strsize, "<I"),
                                   (image_symtab_command + 8, 32, "<I"),
                                   (image_symtab_command + 16, symoff, "<I")):
            damaged = bytearray(original_image)
            struct.pack_into(fmt, damaged, offset, value)
            damaged_image.write_bytes(damaged)
            run(witness_probe, "--verify-image", damaged_image, host_cpu, "library",
                *archive_arguments, status=1)
        duplicate = bytearray(original_image)
        other_entry = symoff if symoff != witness_entry else symoff + 16
        struct.pack_into("<I", duplicate, other_entry, struct.unpack_from("<I", original_image, witness_entry)[0])
        damaged_image.write_bytes(duplicate)
        run(witness_probe, "--verify-image", damaged_image, host_cpu, "library",
            *archive_arguments, status=1)
        damaged_image.write_bytes(original_image[:32])
        run(witness_probe, "--verify-image", damaged_image, host_cpu, "library",
            *archive_arguments, status=1)
        executable_main = root / "witness-executable.c"
        executable_main.write_text(
            "int native_value(void); int helper(void) { return 35; }\n"
            "int main(void) { return native_value() != 42; }\n", encoding="utf-8")
        witness_executable = root / "witness-executable"
        run(clang, executable_main, output_archive, "-Wl,-u,_meo_archive_0", "-o", witness_executable)
        run(witness_executable)
        run(witness_probe, "--verify-image", witness_executable, host_cpu, "executable",
            "native_value", "meo_archive_0")
        stream_probe = root / "stream-link-probe"
        run(cc, "-std=c99", "-I", driver, "-o", stream_probe,
            ROOT / "tests" / "platform/apple/providers/macos_stream_link_probe.c")
        stream_inputs = [root / "stream-input-0", root / "stream-input-1"]
        stream_inputs[0].write_bytes(bytes(range(256)) * 8193)
        stream_inputs[1].write_bytes(bytes(range(255, -1, -1)) * 8194)
        stream_library = root / "stream.dylib"
        for mode in ("consume", "partial", "early", "missing", "bad-slot", "argv-zero",
                     "duplicate-slot", "null-data", "alloc", "pipe1", "pipe2",
                     "fork1", "fork2", "fork3", "fcntl1", "fcntl2", "fcntl3", "fcntl4",
                     "fcntl5", "fcntl6", "pfcntl5", "pfcntl6", "pfcntl7", "pfcntl8",
                     "read1", "write1", "close1", "close2", "map-large", "map-limit",
                     "map-empty", "map-read", "map-alloc1", "map-alloc2", "map-pipe", "map-fork1", "map-fork2",
                     "map-fork3", "map-fcntl5", "map-fcntl6", "map-fcntl7", "map-fcntl8",
                     "map-pfcntl9", "map-close1", "map-close2", "map-close3", "map-close4", "map-bad-slot"):
            run(stream_probe, clang, "unused", "unused", *stream_inputs, stream_library, mode)
        empty_stream = root / "stream-empty"
        empty_stream.write_bytes(b"")
        run(stream_probe, clang, "unused", "unused", empty_stream, stream_inputs[1], stream_library, "consume")
        tiny_stream = root / "stream-tiny"
        tiny_stream.write_bytes(b"x")
        run(stream_probe, clang, "unused", "unused", tiny_stream, empty_stream, stream_library, "partial")
        for mode, signum in (("interrupt", signal.SIGINT), ("interrupt-term", signal.SIGTERM)):
            ready = root / f"stream-backend-ready-{mode}"
            check_interrupted((stream_probe, clang, "unused", ready, *stream_inputs, stream_library, mode),
                              ready, signum, "archive streaming")
        ready = root / "stream-backend-ready-map"
        check_interrupted((stream_probe, clang, "unused", ready, *stream_inputs, stream_library,
                           "map-interrupt"), ready, signal.SIGINT, "linker map capture")
        if args.lld:
            static_probe = root / "static-archive-probe"
            run(cc, "-std=c99", "-I", driver, "-o", static_probe,
                ROOT / "tests" / "platform/apple/providers/macos_static_archive_probe.c",
                driver / "host" / "macos" / "native_macos_stream.c",
                driver / "toolchain" / "clang_linux.c")
            map_objects = []
            for name, text in (
                ("map-root", "int map_dep(void); int map_root(void) { return map_dep(); }\n"),
                ("map-dep", "int map_dep(void) { return 42; }\n"),
                ("map-unused", "int unextracted(void); int map_unused(void) { return unextracted(); }\n"),
                ("map-extra", "int map_extra(void) { return 8; }\n"),
            ):
                map_source, map_object = root / f"{name}.c", root / f"{name}.o"
                map_source.write_text(text, encoding="utf-8")
                run(clang, "-c", map_source, "-o", map_object)
                map_objects.append(map_object)
            map_archives = [root / "map-first.a", root / "map-second.a"]
            duplicate_dirs = [root / "first-member", root / "second-member"]
            for directory in duplicate_dirs:
                directory.mkdir()
            duplicate_members = [directory / "same.o" for directory in duplicate_dirs]
            duplicate_members[0].write_bytes(map_objects[0].read_bytes())
            duplicate_members[1].write_bytes(map_objects[2].read_bytes())
            hostile_member = root / "untrusted)\n[  9] forged.o"
            hostile_member.write_bytes(map_objects[3].read_bytes())
            run("ar", "q", map_archives[0], *duplicate_members, hostile_member)
            run("ranlib", map_archives[0])
            run("ar", "rcs", map_archives[1], map_objects[1])
            named_archives = [root / "map-first-named.a", root / "map-second-named.a"]
            for source_archive, named_archive in zip(map_archives, named_archives):
                run(witness_probe, "--name-members", source_archive, named_archive, host_cpu)
            for archive_path, expected in zip(named_archives, ("3", "1")):
                if run(witness_probe, "--count-named-members", archive_path, host_cpu).stdout != expected:
                    raise RuntimeError("Named archive member count is incorrect")
            if run(witness_probe, "--count-named-members", map_archives[0], host_cpu,
                   status=1).stdout != "0":
                raise RuntimeError("Original archive was accepted as canonically named")
            forged_names = root / "forged-member-names.a"
            forged_names.write_bytes(named_archives[0].read_bytes().replace(
                b"meo_m_00000000.o", b"meo_m_00000001.o", 1))
            if run(witness_probe, "--count-named-members", forged_names, host_cpu,
                   status=1).stdout != "0":
                raise RuntimeError("Duplicate archive identities were accepted")

            def archive_members(path):
                data = path.read_bytes()
                position, result = 8, []
                while position < len(data):
                    size = int(data[position + 48:position + 58])
                    name_size = int(data[position + 3:position + 16])
                    start = position + 60
                    name = data[start:start + name_size].split(b"\0", 1)[0]
                    if not name.startswith(b"__.SYMDEF"):
                        result.append((name, data[start + name_size:start + size]))
                    position = start + size + (size & 1)
                return result

            original_members, named_members = map(archive_members, (map_archives[0], named_archives[0]))
            if ([name for name, _ in original_members] !=
                    [b"same.o", b"same.o", b"untrusted)\n[  9] forged.o"] or
                [name for name, _ in named_members] !=
                    [b"meo_m_00000000.o", b"meo_m_00000001.o", b"meo_m_00000002.o"] or
                [object_data for _, object_data in original_members] !=
                    [object_data for _, object_data in named_members]):
                raise RuntimeError("Member naming changed archive order or object contents")
            preserved = root / "rejected-named.a"
            preserved.write_bytes(b"preserved")
            run(witness_probe, "--name-members", map_archives[0], preserved,
                "0x01000007" if host_cpu == "0x0100000c" else "0x0100000c", status=1)
            malformed_named_input = root / "malformed-name-input.a"
            malformed_named_input.write_bytes(map_archives[0].read_bytes()[:-1])
            run(witness_probe, "--name-members", malformed_named_input, preserved, host_cpu, status=1)
            if preserved.read_bytes() != b"preserved":
                raise RuntimeError("Rejected archive naming changed existing output")
            named_marked = root / "map-first-named-marked.a"
            run(witness_probe, "--local-archive", named_archives[0], named_marked, host_cpu,
                "map_root", "meo_map_witness")
            if run(witness_probe, "--count-named-members", named_marked, host_cpu).stdout != "3":
                raise RuntimeError("Witness rewriting changed archive identities")
            if run(witness_probe, "--count-named-members", malformed_named_input, host_cpu,
                   status=1).stdout != "0":
                raise RuntimeError("Malformed archive exposed a member count")
            for archive_path in (map_archives[0], named_archives[0], named_marked):
                for member, expected in (("0", "17 16 16"), ("1", "16 24 16"), ("2", "16 16 24")):
                    if run(witness_probe, "--member-references", archive_path, host_cpu, member,
                           "map_dep", "map_unused", "map_extra").stdout != expected:
                        raise RuntimeError("Archive member identity did not preserve its references")
                if run(witness_probe, "--member-references", archive_path, host_cpu, "3",
                       "map_dep", status=1).stdout != "16":
                    raise RuntimeError("Invalid archive member index modified reference flags")
            if run(witness_probe, "--member-references", malformed_named_input, host_cpu, "0",
                   "map_dep", status=1).stdout != "16":
                raise RuntimeError("Malformed archive modified member reference flags")
            named_archives[0] = named_marked
            map_main = root / "map-main.c"
            map_main.write_text("#include <unistd.h>\nint map_root(void); "
                                "int test(void) { return getpid() > 0 ? map_root() : 0; }\n",
                                encoding="utf-8")
            map_main_object = root / "map-main.o"
            run(clang, "-c", map_main, "-o", map_main_object)
            map_library = root / "map.dylib"
            report = run(stream_probe, clang, f"-fuse-ld={args.lld.absolute()}", map_main_object,
                         *named_archives, map_library, "map").stdout
            descriptor_line, link_map = report.split("\n", 1)
            descriptors = list(map(int, descriptor_line.split()))
            if (len(descriptors) != 2 or descriptors[0] == descriptors[1] or
                f"/dev/fd/{descriptors[0]}(meo_m_00000000.o)" not in link_map or
                f"/dev/fd/{descriptors[1]}(meo_m_00000000.o)" not in link_map or
                "meo_m_00000001.o" in link_map or "meo_m_00000002.o" in link_map or
                    ctypes.CDLL(str(map_library)).test() != 42):
                raise RuntimeError("Linker map did not identify extracted archive members")
            run(witness_probe, "--verify-local-image", map_library, host_cpu, "library",
                "map_root", "meo_map_witness")
            sdk_path = Path(run("/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path").stdout.strip())
            system_stub = sdk_path / "usr" / "lib" / "libSystem.tbd"
            reported_stubs = [line.split("] ", 1)[1] for line in link_map.splitlines()
                              if "] " in line and line.endswith("/usr/lib/libSystem.tbd")]
            if len(reported_stubs) != 1 or Path(reported_stubs[0]).resolve() != system_stub.resolve():
                raise RuntimeError("Linker map reported an unexpected system stub")
            map_file = root / "linker-map.txt"
            map_file.write_text(link_map, encoding="utf-8")
            parse_args = (map_file, map_library, map_main_object, reported_stubs[0],
                          *descriptors, host_cpu)
            if run(stream_probe, "--parse-map", *parse_args).stdout != "1 0 0 1":
                raise RuntimeError("Link map parser selected incorrect archive members")
            collect_args = (map_file, *named_archives, map_library, map_main_object,
                            reported_stubs[0], *descriptors, host_cpu)
            succeeded, attempts, *flags = map(int, run(static_probe, "--collect-map",
                                                        *collect_args, 0).stdout.split())
            if not succeeded or flags != [25, 16, 24] or not attempts:
                raise RuntimeError("Extracted member references were classified incorrectly")
            prepared_map_library = root / "map-prepared.dylib"
            prepare_args = (map_file, *named_archives, map_main_object, map_library,
                            reported_stubs[0], *descriptors, host_cpu, clang,
                            args.lld.absolute(), prepared_map_library)
            succeeded, prepare_attempts, changed, phase = map(int, run(
                static_probe, "--prepare-map", *prepare_args, 0).stdout.split())
            if (not succeeded or not prepare_attempts or changed or phase != 3 or
                    ctypes.CDLL(str(prepared_map_library)).test() != 42):
                raise RuntimeError("Could not verify transitive static providers without forcing extraction")
            imports = run("/usr/bin/nm", "-m", prepared_map_library).stdout
            if "(undefined) external _getpid (from libSystem)" not in imports:
                raise RuntimeError("Prepared image did not import getpid from libSystem")
            unused_stub_source = root / "map-unused-stub.c"
            unused_stub_source.write_text(
                "int map_root(void); int test(void) { return map_root(); }\n", encoding="utf-8")
            unused_stub_object = root / "map-unused-stub.o"
            run(clang, "-c", unused_stub_source, "-o", unused_stub_object)
            unused_stub_args = (map_file, *named_archives, unused_stub_object, map_library,
                                reported_stubs[0], *descriptors, host_cpu, clang,
                                args.lld.absolute(), prepared_map_library)
            succeeded, _, changed, phase = map(int, run(
                static_probe, "--prepare-map", *unused_stub_args, 0).stdout.split())
            if not succeeded or changed or phase != 3:
                raise RuntimeError("LLVM map omitted or rejected an unused explicit stub")
            if "_getpid" in run("/usr/bin/nm", "-m", prepared_map_library).stdout:
                raise RuntimeError("Unused stub test unexpectedly imported getpid")
            removable_object = root / "map-removable.o"
            removable_object.write_bytes(map_main_object.read_bytes())
            snapshot_args = (map_file, *named_archives, removable_object, map_library,
                             reported_stubs[0], *descriptors, host_cpu, clang,
                             args.lld.absolute(), prepared_map_library)
            succeeded, _, changed, phase = map(int, run(
                static_probe, "--prepare-map", *snapshot_args, 0,
                environment=dict(env, MEO_TEST_REMOVE_OBJECT_AFTER_FIRST="1")).stdout.split())
            if not succeeded or changed or phase != 3 or removable_object.exists():
                raise RuntimeError("Two-link preparation reopened the captured object")
            removable_stub = root / "removable-system.tbd"
            removable_stub.write_bytes(system_stub.read_bytes())
            stub_snapshot_args = (map_file, *named_archives, map_main_object, map_library,
                                  removable_stub, *descriptors, host_cpu, clang,
                                  args.lld.absolute(), prepared_map_library)
            succeeded, _, changed, phase = map(int, run(
                static_probe, "--prepare-map", *stub_snapshot_args, 0,
                environment=dict(env, MEO_TEST_REMOVE_STUB_AFTER_FIRST="1")).stdout.split())
            if not succeeded or changed or phase != 3 or removable_stub.exists():
                raise RuntimeError("Two-link preparation reopened the captured system stub")
            removable_stub.write_bytes(system_stub.read_bytes())
            succeeded, _, changed, phase = map(int, run(
                static_probe, "--prepare-map", *stub_snapshot_args, 0,
                environment=dict(env, MEO_TEST_REPLACE_STUB_AFTER_FIRST="1")).stdout.split())
            if (not succeeded or changed or phase != 3 or
                    removable_stub.read_bytes() != b"replacement"):
                raise RuntimeError("Two-link preparation used a replaced system stub")
            sentinel = b"preserved final image"
            first_sentinel = Path(str(prepared_map_library) + ".first")
            first_sentinel.write_bytes(b"preserved first image")

            def check_unpublished():
                if (prepared_map_library.read_bytes() != sentinel or
                        first_sentinel.read_bytes() != b"preserved first image" or
                        list(root.glob(prepared_map_library.name + ".first.??????")) or
                        list(root.glob(prepared_map_library.name + ".final.??????"))):
                    raise RuntimeError("Failed preparation clobbered output or left staged files")

            for failure in range(1, prepare_attempts + 1):
                prepared_map_library.write_bytes(sentinel)
                succeeded, _, changed, _ = map(int, run(static_probe, "--prepare-map",
                                                        *prepare_args, failure).stdout.split())
                if succeeded or changed:
                    raise RuntimeError(f"Extracted reference preparation failure {failure} was not atomic")
                check_unpublished()
            for mode in ("MEO_TEST_EXTRA_WEAK", "MEO_TEST_EXTRA_INVALID", "MEO_TEST_EXTRA_SHORT"):
                succeeded, _, changed, _ = map(int, run(
                    static_probe, "--prepare-map", *prepare_args, 0,
                    environment=dict(env, **{mode: "1"})).stdout.split())
                if succeeded or changed:
                    raise RuntimeError(f"Invalid extracted references accepted: {mode}")
            competing_source, competing_object = root / "map-competing.c", root / "map-competing.o"
            competing_source.write_text("int map_dep(void) { return 41; }\n", encoding="utf-8")
            run(clang, "-c", competing_source, "-o", competing_object)
            prepared_map_library.write_bytes(sentinel)
            competing_result = run(
                static_probe, "--prepare-map", *prepare_args, 0,
                environment=dict(env, MEO_TEST_COMPETING_OBJECT=str(competing_object)))
            succeeded, _, changed, phase = map(int, competing_result.stdout.split())
            if succeeded or changed or phase != 2:
                raise RuntimeError("Changed archive extraction was not rejected before provider verification: "
                                   + competing_result.stdout + competing_result.stderr)
            check_unpublished()
            succeeded, _, changed, phase = map(int, run(
                static_probe, "--prepare-map", *prepare_args, 0,
                environment=dict(env, MEO_TEST_CORRUPT_TRANSITIVE="1")).stdout.split())
            if succeeded or changed or phase != 3:
                raise RuntimeError("Transitive provider witness was not verified")
            check_unpublished()
            for failure in range(1, attempts + 1):
                succeeded, _, *flags = map(int, run(static_probe, "--collect-map",
                                                    *collect_args, failure).stdout.split())
                if succeeded or flags != [16, 16, 16]:
                    raise RuntimeError(f"Extracted reference allocation failure {failure} was not atomic")
            bad_object = bytearray(map_objects[1].read_bytes())
            position, symtab = 32, None
            for _ in range(struct.unpack_from("<I", bad_object, 16)[0]):
                kind, length = struct.unpack_from("<II", bad_object, position)
                if kind == 2:
                    symtab = struct.unpack_from("<IIII", bad_object, position + 8)
                    break
                position += length
            if symtab is None:
                raise RuntimeError("Selected dependency object has no symbol table")
            offset, count, strings, _ = symtab
            for i in range(count):
                entry = offset + i * 16
                name_offset = struct.unpack_from("<I", bad_object, entry)[0]
                if bad_object[strings + name_offset:].split(b"\0", 1)[0] == b"_map_dep":
                    bad_object[entry + 4] = 7
                    break
            else:
                raise RuntimeError("Selected dependency symbol not found")
            bad_selected_archive = root / "invalid-selected-member.a"
            bad_archive_data = bytearray(named_archives[1].read_bytes())
            member_offset = bad_archive_data.find(map_objects[1].read_bytes())
            if member_offset < 0:
                raise RuntimeError("Selected dependency member not found")
            bad_archive_data[member_offset:member_offset + len(bad_object)] = bad_object
            bad_selected_archive.write_bytes(bad_archive_data)
            succeeded, _, *flags = map(int, run(
                static_probe, "--collect-map", map_file, named_archives[0], bad_selected_archive,
                map_library, map_main_object, reported_stubs[0], *descriptors, host_cpu, 0).stdout.split())
            if succeeded or flags != [16, 16, 16]:
                raise RuntimeError("Malformed extracted member modified reference flags")
            succeeded, _, *flags = map(int, run(
                static_probe, "--collect-map", map_file, map_archives[0], named_archives[1],
                map_library, map_main_object, reported_stubs[0], *descriptors, host_cpu, 0).stdout.split())
            if succeeded or flags != [16, 16, 16]:
                raise RuntimeError("Unnormalized archive was accepted for extracted references")
            for mode in ("--parse-map-fail", "--parse-map-short", "--parse-map-bad-fds"):
                if run(stream_probe, mode, *parse_args, status=1).stdout != "9 9 9 9":
                    raise RuntimeError("Rejected link map inputs modified output")
            object_fd = max(descriptors) + 10
            map_file.write_text(link_map.replace(str(map_main_object), f"/dev/fd/{object_fd}", 1),
                                encoding="utf-8")
            if run(stream_probe, "--parse-map-object", map_file, map_library, object_fd,
                   reported_stubs[0], *descriptors, host_cpu).stdout != "1 0 0 1":
                raise RuntimeError("Link map parser rejected a streamed object")
            stub_fd = object_fd + 1
            streamed_map = link_map.replace(str(map_main_object), f"/dev/fd/{object_fd}", 1).replace(
                reported_stubs[0], f"/dev/fd/{stub_fd}", 1)
            map_file.write_text(streamed_map, encoding="utf-8")
            dynamic_args = (map_file, map_library, object_fd, stub_fd, *descriptors, host_cpu)
            if run(stream_probe, "--parse-map-dynamic", *dynamic_args).stdout != "1 0 0 1":
                raise RuntimeError("Link map parser rejected a streamed dynamic input")
            for mode in ("--parse-map-object", "--parse-map-dynamic-conflict"):
                if run(stream_probe, mode, *dynamic_args, status=1).stdout != "9 9 9 9":
                    raise RuntimeError("Link map accepted an unknown or overlapping dynamic descriptor")
            map_prefix = (f"# Path: {map_library}\n"
                          f"# Arch: {'arm64' if host_cpu == '0x0100000c' else 'x86_64'}\n"
                          f"# Object files:\n[  0] linker synthesized\n[  1] /dev/fd/{object_fd}\n")
            map_suffix = ("# Sections:\n# Address\tSize\tSegment\tSection\n"
                          "# Symbols:\n# Address\tSize\tFile\tName\n")
            for records in ("", f"[  2] /dev/fd/{stub_fd}\n[  3] /dev/fd/{stub_fd}\n",
                            f"[  2] /dev/fd/{stub_fd + 1}\n"):
                map_file.write_text(map_prefix + records + map_suffix, encoding="utf-8")
                if run(stream_probe, "--parse-map-dynamic", *dynamic_args,
                       status=1).stdout != "9 9 9 9":
                    raise RuntimeError("Missing, duplicate, or unknown dynamic input was accepted")
            map_file.write_text(map_prefix + f"[  2] /dev/fd/{stub_fd}\n" + map_suffix,
                                encoding="utf-8")
            if run(stream_probe, "--parse-map-dynamic", *dynamic_args).stdout != "0 0 0 0":
                raise RuntimeError("Valid dynamic input map was rejected")
            if run(stream_probe, "--parse-map-dynamic-fail", *dynamic_args,
                   status=1).stdout != "9 9 9 9":
                raise RuntimeError("Dynamic map allocation failure modified selection")
            # A syntactically valid map can omit an unconditional object.
            # The allowed paths alone must not make that map acceptable.
            missing_object_map = (f"# Path: {map_library}\n"
                                  f"# Arch: {'arm64' if host_cpu == '0x0100000c' else 'x86_64'}\n"
                                  "# Object files:\n[  0] linker synthesized\n"
                                  "# Sections:\n# Address\tSize\tSegment\tSection\n"
                                  "# Symbols:\n# Address\tSize\tFile\tName\n")
            map_file.write_text(missing_object_map, encoding="utf-8")
            if run(stream_probe, "--parse-map-object", map_file, map_library, object_fd,
                   reported_stubs[0], *descriptors, host_cpu, status=1).stdout != "9 9 9 9":
                raise RuntimeError("Map omitting a streamed object was accepted or modified selection")
            map_file.write_text(link_map, encoding="utf-8")
            archive_record = next(line for line in link_map.splitlines()
                                  if f"/dev/fd/{descriptors[0]}(meo_m_00000000.o)" in line)
            for bad in (
                link_map.replace("# Object files:", "# Objects:", 1),
                link_map.replace("# Arch: arm64" if host_cpu == "0x0100000c" else "# Arch: x86_64",
                                 "# Arch: unknown", 1),
                link_map.replace(str(map_main_object), str(root / "unexpected.o"), 1),
                link_map.replace(archive_record, archive_record + "\n" + archive_record, 1),
                link_map.replace("meo_m_00000000.o", "meo_m_00000003.o", 1),
                link_map.replace("meo_m_00000000.o", "meo_m_0000000G.o", 1),
                link_map.replace(f"/dev/fd/{descriptors[0]}", f"/dev/fd/0{descriptors[0]}", 1),
                link_map.replace(f"/dev/fd/{descriptors[0]}", "/dev/fd/99999999999999999999", 1),
                link_map.replace("# Symbols:", "# Missing symbols:", 1),
                link_map.replace("# Sections:", "# Sections:\n# Object files:", 1),
                link_map.replace("# Sections:", "# Sections:\0", 1),
                link_map.replace("# Sections:", "# Sections:\r", 1),
                link_map.split("# Symbols:", 1)[0] + "# Symbols:\n",
                link_map[:-1],
            ):
                if bad == link_map:
                    raise RuntimeError("Invalid link map fixture did not change the map")
                map_file.write_text(bad, encoding="utf-8")
                if run(stream_probe, "--parse-map", *parse_args, status=1).stdout != "9 9 9 9":
                    raise RuntimeError("Rejected link map modified selection")
                succeeded, _, *flags = map(int, run(static_probe, "--collect-map",
                                                    *collect_args, 0).stdout.split())
                if succeeded or flags != [16, 16, 16]:
                    raise RuntimeError("Rejected link map modified extracted references")
            duplicate_map = (f"# Path: {map_library}\n"
                             f"# Arch: {'arm64' if host_cpu == '0x0100000c' else 'x86_64'}\n"
                             f"# Object files:\n[  0] linker synthesized\n"
                             f"[  1] /dev/fd/{descriptors[0]}(meo_m_00000000.o)\n"
                             f"[  2] /dev/fd/{descriptors[0]}(meo_m_00000000.o)\n"
                             "# Sections:\n# Symbols:\n")
            map_file.write_text(duplicate_map, encoding="utf-8")
            if run(stream_probe, "--parse-map", *parse_args, status=1).stdout != "9 9 9 9":
                raise RuntimeError("Duplicate archive member map entry was accepted")
            local_llvm_library = root / "local-witness-llvm.dylib"
            run(clang, "-dynamiclib", f"-fuse-ld={args.lld.absolute()}", witness_main, local_archive,
                "-Wl,-dead_strip", "-Wl,-u,_native_value", "-Wl,-u,_other_value",
                "-Wl,-u,_third_value", "-o", local_llvm_library)
            if ctypes.CDLL(str(local_llvm_library)).test() != 126:
                raise RuntimeError("LLVM local witness archive changed provider calls")
            run(witness_probe, "--verify-local-image", local_llvm_library, host_cpu, "library", *local_arguments)
            run(clang, "-dynamiclib", f"-fuse-ld={args.lld.absolute()}", witness_main, local_archive,
                "-Wl,-u,_native_value", "-Wl,-u,_other_value", "-Wl,-u,_third_value",
                "-Wl,-exported_symbols_list," + str(export_list), "-o", local_llvm_library)
            run(witness_probe, "--verify-local-image", local_llvm_library, host_cpu, "library", *local_arguments)
            run(clang, "-dynamiclib", f"-fuse-ld={args.lld.absolute()}", witness_main, local_archive,
                collision_object, "-Wl,-u,_native_value", "-Wl,-u,_other_value",
                "-Wl,-u,_third_value", "-o", local_llvm_library)
            run(witness_probe, "--verify-local-image", local_llvm_library, host_cpu, "library",
                *local_arguments, status=1)
            streams, local_streams = [], []
            for i in range(2):
                stream_source = root / f"stream-{i}.c"
                stream_object = root / f"stream-{i}.o"
                stream_archive = root / f"stream-{i}.a"
                stream_marked = root / f"stream-{i}-marked.a"
                stream_local = root / f"stream-{i}-local.a"
                stream_source.write_text(
                    f"const char filler_{i}[1048576] = {{1}};\n"
                    f"int stream_value_{i}(void) {{ return {i + 20}; }}\n", encoding="utf-8")
                run(clang, "-c", stream_source, "-o", stream_object)
                run("ar", "rcs", stream_archive, stream_object)
                run(witness_probe, "--archive", stream_archive, stream_marked, host_cpu,
                    f"stream_value_{i}", f"meo_stream_{i}")
                run(witness_probe, "--local-archive", stream_archive, stream_local, host_cpu,
                    f"stream_value_{i}", f"meo_stream_{i}")
                streams.append(stream_marked)
                local_streams.append(stream_local)
            stream_main = root / "stream-main.c"
            stream_main.write_text(
                "int stream_value_0(void); int stream_value_1(void);\n"
                "int test(void) { return stream_value_0() + stream_value_1(); }\n", encoding="utf-8")
            run(stream_probe, clang, f"-fuse-ld={args.lld.absolute()}", stream_main,
                *streams, stream_library, "success")
            linked_stream = ctypes.CDLL(str(stream_library))
            if linked_stream.test() != 41 or any(
                    ctypes.cast(getattr(linked_stream, f"stream_value_{i}"), ctypes.c_void_p).value !=
                    ctypes.cast(getattr(linked_stream, f"meo_stream_{i}"), ctypes.c_void_p).value
                    for i in range(2)):
                raise RuntimeError("LLVM streamed archives lost a provider or witness")
            run(witness_probe, "--verify-image", stream_library, host_cpu, "library",
                "stream_value_0", "meo_stream_0", "stream_value_1", "meo_stream_1")
            local_stream_library = root / "stream-local.dylib"
            run(stream_probe, clang, f"-fuse-ld={args.lld.absolute()}", stream_main,
                *local_streams, local_stream_library, "local")
            if ctypes.CDLL(str(local_stream_library)).test() != 41:
                raise RuntimeError("LLVM streamed local witness archives changed provider calls")
            run(witness_probe, "--verify-local-image", local_stream_library, host_cpu, "library",
                "stream_value_0", "meo_stream_0", "stream_value_1", "meo_stream_1")
            other_arch = "x86_64" if host_cpu == "0x0100000c" else "arm64"
            other_cpu = "0x01000007" if host_cpu == "0x0100000c" else "0x0100000c"
            other_source = root / "other-image.c"
            other_object = root / "other-image.o"
            other_archive = root / "other-image.a"
            other_marked = root / "other-image-marked.a"
            other_image = root / "other-image.dylib"
            other_source.write_text("int other_provider(void) { return 17; }\n", encoding="utf-8")
            run(clang, "-target", f"{other_arch}-apple-macos11", "-c", other_source, "-o", other_object)
            run("ar", "rcs", other_archive, other_object)
            run(witness_probe, "--archive", other_archive, other_marked, other_cpu,
                "other_provider", "meo_other_witness")
            run(clang, "-target", f"{other_arch}-apple-macos11", "-dynamiclib",
                f"-fuse-ld={args.lld.absolute()}", other_marked, "-Wl,-u,_meo_other_witness",
                "-o", other_image)
            run(witness_probe, "--verify-image", other_image, other_cpu, "library",
                "other_provider", "meo_other_witness")
            run(witness_probe, "--verify-image", other_image, host_cpu, "library",
                "other_provider", "meo_other_witness", status=1)
            run(witness_probe, "--local-archive", other_archive, other_marked, other_cpu,
                "other_provider", "meo_other_local")
            run(clang, "-target", f"{other_arch}-apple-macos11", "-dynamiclib",
                f"-fuse-ld={args.lld.absolute()}", other_marked, "-Wl,-u,_other_provider",
                "-o", other_image)
            run(witness_probe, "--verify-local-image", other_image, other_cpu, "library",
                "other_provider", "meo_other_local")
        preserved_archive = root / "preserved-witness.a"
        preserved_archive.write_bytes(b"preserved")
        broken_archive = root / "broken-witness.a"
        broken_archive.write_bytes(input_archive.read_bytes()[:-1])
        run(witness_probe, "--check-names", broken_archive, host_cpu, "meo_available_0", status=1)
        for path, names in (
                (broken_archive, archive_arguments),
                (input_archive, ("missing", "meo_archive_0")),
                (input_archive, ("native_value", "meo_blocked")),
                (input_archive, ("native_value", "meo_hidden")),
                (input_archive, ("native_value", "meo_archive_0", "third_value", "meo_archive_0")),
                (input_archive, ("native_value", "third_value"))):
            run(witness_probe, "--archive", path, preserved_archive, host_cpu, *names, status=1)
            if preserved_archive.read_bytes() != b"preserved":
                raise RuntimeError("Rejected witness archive changed existing output")
        original_object = witness_object.read_bytes()
        command_position = 32
        symtab_offset = dysymtab_offset = section_with_relocation = version_offset = None
        for _ in range(struct.unpack_from("<I", original_object, 16)[0]):
            kind, length = struct.unpack_from("<II", original_object, command_position)
            if kind == 2:
                symtab_offset = command_position
            elif kind == 0xb:
                dysymtab_offset = command_position
            elif kind in (0x32, 0x24):
                version_offset = command_position
            elif kind == 0x19:
                for index in range(struct.unpack_from("<I", original_object, command_position + 64)[0]):
                    section = command_position + 72 + 80 * index
                    if struct.unpack_from("<I", original_object, section + 60)[0]:
                        section_with_relocation = section
            command_position += length
        if None in (symtab_offset, dysymtab_offset, section_with_relocation, version_offset):
            raise RuntimeError("Witness fixture did not contain expected Mach-O metadata")
        symbol_offset = struct.unpack_from("<I", original_object, symtab_offset + 8)[0]
        reloc_offset = struct.unpack_from("<I", original_object, section_with_relocation + 56)[0]
        overlap, bad_relocation, bad_groups, bad_symbol_group, unknown_command = (
            bytearray(original_object) for _ in range(5))
        struct.pack_into("<I", overlap, section_with_relocation + 56, symbol_offset)
        struct.pack_into("<I", bad_relocation, reloc_offset + 4, 0x08ffffff)
        struct.pack_into("<I", bad_groups, dysymtab_offset + 24, 0xffffffff)
        first_undefined = struct.unpack_from("<I", original_object, dysymtab_offset + 24)[0]
        bad_symbol_group[symbol_offset + first_undefined * 16 + 4] = 0x0f
        struct.pack_into("<I", unknown_command, version_offset, 0xc)
        bad_object = root / "bad-witness.o"
        preserved = root / "preserved-witness.o"
        preserved.write_bytes(b"preserved")
        for contents, provider, witness, cpu in (
                (original_object[:-1], "native_value", "meo_witness_0", host_cpu),
                (original_object, "missing", "meo_witness_0", host_cpu),
                (original_object, "native_value", "helper", host_cpu),
                (original_object, "native_value", "meo_witness_0",
                 "0x01000007" if host_cpu == "0x0100000c" else "0x0100000c"),
                (overlap, "native_value", "meo_witness_0", host_cpu),
                (bad_relocation, "native_value", "meo_witness_0", host_cpu),
                (bad_groups, "native_value", "meo_witness_0", host_cpu),
                (bad_symbol_group, "native_value", "meo_witness_0", host_cpu),
                (unknown_command, "native_value", "meo_witness_0", host_cpu),
                (twice.read_bytes(), "native_value", "meo_witness_1", host_cpu)):
            bad_object.write_bytes(contents)
            run(witness_probe, bad_object, preserved, provider, witness, cpu, status=1)
            if preserved.read_bytes() != b"preserved":
                raise RuntimeError("Rejected witness object changed existing output")
        other_witness_object, other_marked = root / "witness-other.o", root / "marked-other.o"
        other_arch = "x86_64" if host_cpu == "0x0100000c" else "arm64"
        other_cpu = "0x01000007" if host_cpu == "0x0100000c" else "0x0100000c"
        run(clang, "-target", f"{other_arch}-apple-macos11", "-c", witness_source, "-o", other_witness_object)
        run(witness_probe, other_witness_object, other_marked, "native_value", "meo_witness_0", other_cpu)
        names = run("nm", "-g", other_marked).stdout
        if "_native_value" not in names or "_meo_witness_0" not in names:
            raise RuntimeError("Cross-architecture witness object lost its symbols")
        if args.lld:
            # A successful kernel PID is positive and cannot equal the archive
            # sentinel. -nostdlib prevents an implicit -lSystem from changing
            # the order under test.
            pid_source, pid_object = root / "system-pid.c", root / "system-pid.o"
            pid_source.write_text(
                "#include <sys/types.h>\n#include <sys/syscall.h>\n#include <unistd.h>\n"
                "int main(int argc, char **argv) {\n"
                "    long actual = syscall(SYS_getpid);\n"
                "    pid_t selected = getpid();\n"
                "    if (actual <= 0 || argc != 2) return 1;\n"
                "    return argv[1][0] == 'a' ? selected != -1 : selected != actual;\n"
                "}\n", encoding="utf-8")
            run(clang, "-c", pid_source, "-o", pid_object)
            for order, inputs in (("archive-first", (system_archive, "-lSystem")),
                                  ("system-first", ("-lSystem", system_archive))):
                pid_image, pid_map = root / f"{order}-pid", root / f"{order}-pid.map"
                run(clang, f"-fuse-ld={args.lld.absolute()}", "-nostdlib",
                    "-isysroot", sdk_path, pid_object, *inputs,
                    f"-Wl,-map,{pid_map}", "-o", pid_image)
                run(pid_image, order)
                run(pid_image, "system-first" if order == "archive-first" else "archive-first",
                    status=1)
                object_table = pid_map.read_text(encoding="utf-8").split(
                    "# Object files:\n", 1)[1].split("# Sections:\n", 1)[0]
                entries = [line.split("] ", 1)[1] for line in object_table.splitlines()
                           if "] " in line]
                member = f"{system_archive}({system_object.name})"
                if entries.count(member) != (1 if order == "archive-first" else 0):
                    raise RuntimeError(f"{order}: incorrect archive member selection in linker map")
                if sum(Path(entry).resolve() == system_stub.resolve() for entry in entries) != 1:
                    raise RuntimeError(f"{order}: linker map did not identify the system stub")
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", archive, source, generated)
        manual_archive = root / "manual-archive"
        run(clang, "-std=c99", "-o", manual_archive, generated, archive, "-lm")
        if run(manual_archive).stdout != "3\n":
            raise RuntimeError("Manually linked static archive produced incorrect output")
        generated.write_text("preserved", encoding="utf-8")
        indexed_archive = archive.read_bytes()
        name_size = int(indexed_archive[11:24])
        table = 68 + name_size
        member = struct.unpack_from("<I", indexed_archive, table + 8)[0]
        for field in (table + 4, table + 8):
            malformed = bytearray(indexed_archive)
            struct.pack_into("<I", malformed, field, 0xffffffff)
            bad = root / "bad-index.a"
            bad.write_bytes(malformed)
            run(compiler, "--emit-c", "--c-header", header, "--native-lib", bad, source, generated,
                status=1, contains="malformed, unsupported, or incompatible macOS static archive")
        for malformed in (indexed_archive[:-1], indexed_archive[:member + 60]):
            bad = root / "truncated.a"
            bad.write_bytes(malformed)
            run(compiler, "--emit-c", "--c-header", header, "--native-lib", bad, source, generated,
                status=1, contains="malformed, unsupported, or incompatible macOS static archive")
        bad_object_source, bad_object = root / "bad-provider.c", root / "bad-provider.o"
        bad_archive = root / "bad-provider.a"
        for declaration, diagnostic in (("long long add = 1;", "malformed, unsupported, or incompatible"),
                                        ("void other(void) {}", "no explicitly supplied native library provides")):
            bad_object_source.write_text(declaration, encoding="utf-8")
            run(clang, "-c", bad_object_source, "-o", bad_object)
            if bad_archive.exists():
                bad_archive.unlink()
            run("ar", "rcs", bad_archive, bad_object)
            run(compiler, "--emit-c", "--c-header", header, "--native-lib", bad_archive, source, generated,
                status=1, contains=diagnostic)
        ios_object, ios_archive = root / "ios-provider.o", root / "ios-provider.a"
        host_cpu = "arm64" if platform.machine().lower() == "arm64" else "x86_64"
        bad_object_source.write_text("long long add(long long a, long long b) { return a+b; }",
                                     encoding="utf-8")
        run(clang, "-target", f"{host_cpu}-apple-ios15.0-simulator", "-c", bad_object_source, "-o", ios_object)
        run("ar", "rcs", ios_archive, ios_object)
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", ios_archive, source, generated,
            status=1, contains="malformed, unsupported, or incompatible macOS static archive")
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", archive,
            "--native-lib", providers[0], source, generated,
            status=1, contains="multiple explicitly supplied native libraries provide")
        second_object, duplicate_archive = root / "scalar-second.o", root / "duplicate.a"
        run(clang, "-c", provider_source, "-o", second_object)
        run("ar", "rcs", duplicate_archive, object_file, second_object)
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", duplicate_archive, source, generated,
            status=1, contains="malformed, unsupported, or incompatible macOS static archive")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("Invalid archive changed previous generated output")
        no_snapshot_backend = root / "no-snapshot-backend"
        no_snapshot_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            "if '-c' not in sys.argv and any(arg.startswith('/dev/fd/') for arg in sys.argv):\n"
            "    sys.exit(10)\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n", encoding="utf-8")
        no_snapshot_backend.chmod(0o755)
        for options in ([], [unsafe]):
            result = run(compiler, *options, "--c-header", header, "--native-lib", providers[0], source,
                         environment=dict(env, MEO_CLANG=str(no_snapshot_backend)))
            if options and "unsafe native snapshots have been removed" not in result.stderr:
                raise RuntimeError("Retired unsafe flag did not warn")
            if run(executable).stdout != "3\n":
                raise RuntimeError("Deferred native linking used a library snapshot")
        previous_deferred = executable.read_bytes()
        corrupt_backend = root / "corrupt-deferred-backend"
        corrupt_backend.write_text(
            f"#!{sys.executable}\n"
            "import pathlib, struct, subprocess, sys\n"
            f"status = subprocess.call([{str(clang)!r}] + sys.argv[1:])\n"
            "if status or '-c' in sys.argv: sys.exit(status)\n"
            "path = pathlib.Path(sys.argv[sys.argv.index('-o') + 1])\n"
            "data = bytearray(path.read_bytes())\n"
            "u32 = lambda p: struct.unpack_from('<I', data, p)[0]\n"
            "position = 32\n"
            "for i in range(u32(16)):\n"
            "    kind, length = struct.unpack_from('<II', data, position)\n"
            "    if kind == 0x80000034:\n"
            "        fix = u32(position + 8); break\n"
            "    position += length\n"
            "else: sys.exit(11)\n"
            "imports, strings, count = u32(fix + 8), u32(fix + 12), u32(fix + 16)\n"
            "for i in range(count):\n"
            "    entry = fix + imports + i * 4; value = u32(entry)\n"
            "    start = fix + strings + (value >> 9)\n"
            "    if data[start:start + 5] == b'_add\\0':\n"
            "        struct.pack_into('<I', data, entry, (value & ~0x1ff) | 2); break\n"
            "else: sys.exit(12)\n"
            "path.write_bytes(data)\n", encoding="utf-8")
        corrupt_backend.chmod(0o755)
        run(compiler, "--c-header", header, "--native-lib", providers[0], source,
            status=1, contains="could not bind validated macOS native imports",
            environment=dict(env, MEO_CLANG=str(corrupt_backend)))
        if executable.read_bytes() != previous_deferred:
            raise RuntimeError("Invalid deferred import replaced existing output")
        versioned = root / "versioned.dylib"
        run(clang, "-dynamiclib", "-current_version", "3.2", "-compatibility_version", "2.0",
            "-o", versioned, provider_source)
        run(compiler, "--c-header", header, "--native-lib", versioned, source)
        image = executable.read_bytes()
        position = 32
        for _ in range(struct.unpack_from("<I", image, 16)[0]):
            kind, length = struct.unpack_from("<II", image, position)
            if kind == 0xc:
                offset, _, current, compatibility = struct.unpack_from("<IIII", image, position + 8)
                end = image.index(b"\0", position + offset, position + length)
                if image[position + offset:end] == str(versioned).encode():
                    if (current, compatibility) != (0x30200, 0x20000):
                        raise RuntimeError("Deferred link lost dylib version requirements")
                    break
            position += length
        else:
            raise RuntimeError("Deferred link did not record the versioned dylib")
        if run(executable).stdout != "3\n":
            raise RuntimeError("Versioned deferred dylib failed at runtime")
        original_source = source.read_text(encoding="utf-8")
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { print(5); }', encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", providers[0], source)
        if run(executable).stdout != "5\n":
            raise RuntimeError("Unused deferred native declaration changed program output")
        source.write_text(original_source, encoding="utf-8")
        second_source, second_library = root / "second.c", root / "second.dylib"
        second_source.write_text("#include <stdint.h>\nint64_t subtract(int64_t a, int64_t b) { return a-b; }\n",
                                 encoding="utf-8")
        run(clang, "-std=c99", "-dynamiclib", "-o", second_library, second_source)
        multi_header, multi_source = root / "multi.h", root / "multi.meo"
        multi_header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n"
                                "int64_t subtract(int64_t, int64_t);\n", encoding="utf-8")
        multi_source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue);\n'
                                'extern "C" int64 subtract(int64 aValue, int64 bValue);\n'
                                'void main() { unsafe { print(add(1, 2)); print(subtract(2, 1)); } }\n',
                                encoding="utf-8")
        run(compiler, "--emit-c", "--c-header", multi_header, "--native-lib", archive,
            "--native-lib", second_library, multi_source, root / "multi.c")
        run(compiler, unsafe, "--c-header", multi_header, "--native-lib", second_library,
            "--native-lib", providers[0], multi_source)
        if run(multi_source.with_suffix("")).stdout != "3\n1\n":
            raise RuntimeError("Multiple native providers produced incorrect output")
        run(compiler, "--c-header", multi_header, "--native-lib", second_library,
            "--native-lib", providers[0], multi_source)
        if run(multi_source.with_suffix("")).stdout != "3\n1\n":
            raise RuntimeError("Deferred multiple native providers produced incorrect output")
        universal = root / "universal.dylib"
        slices = []
        for arch in ("arm64", "x86_64"):
            thin = root / f"{arch}.dylib"
            run(clang, "-std=c99", "-arch", arch, "-dynamiclib",
                f"-Wl,-install_name,{universal}", "-o", thin, provider_source)
            slices.append(thin)
        run("/usr/bin/lipo", "-create", *slices, "-output", universal)
        run(compiler, unsafe, "--c-header", header, "--native-lib", universal, source)
        if run(executable).stdout != "3\n":
            raise RuntimeError("Universal dylib source build produced incorrect output")
        other_arch = slices[1 if platform.machine().lower() == "arm64" else 0]
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", other_arch,
            source, generated, status=1, contains="malformed, unsupported, or incompatible")
        ambiguous = bytearray(universal.read_bytes())
        ambiguous[28:36] = ambiguous[8:16]
        ambiguous_library = root / "ambiguous.dylib"
        ambiguous_library.write_bytes(ambiguous)
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", ambiguous_library,
            source, generated, status=1, contains="malformed, unsupported, or incompatible")
        original_provider = providers[0].read_bytes()
        replacing_backend = root / "replacing-backend"
        replacing_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, pathlib, sys\n"
            "if '-c' not in sys.argv:\n"
            "    pathlib.Path(os.environ['MEO_TEST_PROVIDER']).write_bytes(b'replaced')\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n", encoding="utf-8")
        replacing_backend.chmod(0o755)
        try:
            run(compiler, "--c-header", header, "--native-lib", providers[0], source,
                environment=dict(env, MEO_CLANG=str(replacing_backend), MEO_TEST_PROVIDER=str(providers[0])))
            providers[0].write_bytes(original_provider)
            if run(executable).stdout != "3\n":
                raise RuntimeError("Deferred link did not preserve the inspected native provider")
            run(compiler, unsafe, "--c-header", header, "--native-lib", providers[0], source,
                environment=dict(env, MEO_CLANG=str(replacing_backend), MEO_TEST_PROVIDER=str(providers[0])))
        finally:
            providers[0].write_bytes(original_provider)
        if run(executable).stdout != "3\n":
            raise RuntimeError("Retired unsafe flag did not preserve deferred native binding")
        library_probe = root / "library-allocation-probe"
        driver = ROOT / "driver"
        run(cc, "-std=c99", "-I", driver, "-o", library_probe,
            ROOT / "tests" / "platform/apple/providers/macos_native_library_probe.c",
            driver / "toolchain" / "clang_linux.c")
        for stage in (0, 1):
            succeeded, attempts, os_attempts = map(
                int, run(library_probe, providers[0], 0, stage, 0).stdout.split())
            if not succeeded or not attempts:
                raise RuntimeError("Library allocation probe did not exercise a successful validation")
            for failure in range(1, attempts + 1):
                succeeded, _, _ = map(
                    int, run(library_probe, providers[0], failure, stage, 0).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Library allocation failure {failure} was not propagated")
            for failure in range(1, os_attempts + 1):
                succeeded, _, _ = map(
                    int, run(library_probe, providers[0], 0, stage, failure).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Library staging failure {failure} was not propagated")
        for stage, input_path in ((2, witness_object), (3, input_archive), (4, archive_library),
                                  (5, witness_object), (6, input_archive), (7, local_library)):
            succeeded, attempts, _ = map(int, run(library_probe, input_path, 0, stage, 0).stdout.split())
            if not succeeded or attempts < 2:
                raise RuntimeError("Witness allocation probe did not exercise successful marking")
            for failure in range(1, attempts + 1):
                succeeded, _, _ = map(
                    int, run(library_probe, input_path, failure, stage, 0).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Witness allocation failure {failure} was not propagated")
        succeeded, attempts, _ = map(int, run(library_probe, input_archive, 0, 8, 0).stdout.split())
        if not succeeded or attempts < 1:
            raise RuntimeError("Witness name check did not exercise archive allocation")
        for failure in range(1, attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, input_archive, failure, 8, 0).stdout.split())
            if succeeded:
                raise RuntimeError(f"Witness name allocation failure {failure} was not propagated")
        succeeded, attempts, os_attempts = map(int, run(library_probe, archive, 0, 0, 0).stdout.split())
        if not succeeded or not attempts:
            raise RuntimeError("Archive allocation probe did not exercise successful validation")
        for failure in range(1, attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, archive, failure, 0, 0).stdout.split())
            if succeeded:
                raise RuntimeError(f"Archive allocation failure {failure} was not propagated")
        for failure in range(1, os_attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, archive, 0, 0, failure).stdout.split())
            if succeeded:
                raise RuntimeError(f"Archive I/O failure {failure} was not propagated")
        succeeded, attempts, os_attempts = map(int, run(library_probe, archive, 0, 9, 0).stdout.split())
        if not succeeded or not attempts:
            raise RuntimeError("Archive snapshot probe did not exercise successful validation")
        for failure in range(1, attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, archive, failure, 9, 0).stdout.split())
            if succeeded:
                raise RuntimeError(f"Archive snapshot allocation failure {failure} was not propagated")
        for failure in range(1, os_attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, archive, 0, 9, failure).stdout.split())
            if succeeded:
                raise RuntimeError(f"Archive snapshot I/O failure {failure} was not propagated")
        replacement_archive = root / "replacement-snapshot.a"
        replacement_archive.write_bytes(archive.read_bytes())
        succeeded, _, _ = map(int, run(library_probe, replacement_archive, 0, 10, 0).stdout.split())
        if not succeeded or replacement_archive.read_bytes() != b"replaced":
            raise RuntimeError("Archive snapshot changed after replacing its source")
        for first, second in ((archive, second_library), (second_library, archive)):
            succeeded, attempts, os_attempts = map(int, run(library_probe, first, 0, 11, 0, second).stdout.split())
            if not succeeded:
                raise RuntimeError("Mixed archive and dylib provider snapshots are incorrect")
            for failure in range(1, attempts + 1):
                succeeded, _, _ = map(int, run(library_probe, first, failure, 11, 0, second).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Mixed snapshot allocation failure {failure} was not propagated")
            for failure in range(1, os_attempts + 1):
                succeeded, _, _ = map(int, run(library_probe, first, 0, 11, failure, second).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Mixed snapshot I/O failure {failure} was not propagated")
        succeeded, _, _ = map(int, run(library_probe, archive, 0, 11, 0, providers[0]).stdout.split())
        if succeeded:
            raise RuntimeError("Mixed archive and dylib validation accepted duplicate providers")
        succeeded, _, _ = map(int, run(library_probe, universal_archive, 0, 12, 0, archive).stdout.split())
        if not succeeded:
            raise RuntimeError("Universal archive snapshot did not preserve the selected slice")
        runtime = Path(run(clang, "-print-libgcc-file-name").stdout.strip())
        runtime_slice = root / "clang-runtime-slice.a"
        runtime_bytes = runtime.read_bytes()
        if runtime_bytes[:4] == b"\xca\xfe\xba\xbe":
            runtime_arch = "arm64" if platform.machine().lower() == "arm64" else "x86_64"
            run("/usr/bin/lipo", "-thin", runtime_arch, "-output", runtime_slice, runtime)
            cpu_type = 0x0100000c if runtime_arch == "arm64" else 0x01000007
            cpu_subtype = 0 if runtime_arch == "arm64" else 3
            entries = struct.unpack_from(">I", runtime_bytes, 4)[0]
            selected = next(i for i in range(entries)
                            if struct.unpack_from(">II", runtime_bytes, 8 + i * 20) ==
                            (cpu_type, cpu_subtype))
            other_slice = next(i for i in range(entries) if i != selected)
            for mode in ("duplicate", "overlap", "missing"):
                malformed = bytearray(runtime_bytes)
                chosen, different = 8 + selected * 20, 8 + other_slice * 20
                if mode == "duplicate":
                    malformed[different:different + 8] = malformed[chosen:chosen + 8]
                elif mode == "overlap":
                    malformed[different + 8:different + 16] = malformed[chosen + 8:chosen + 16]
                    struct.pack_into(">I", malformed, different + 16, 0)
                else:
                    struct.pack_into(">I", malformed, chosen + 4, 0xffffffff)
                bad_runtime = root / f"bad-runtime-{mode}.a"
                bad_runtime.write_bytes(malformed)
                succeeded, _, _ = map(int, run(library_probe, bad_runtime, 0, 15, 0, runtime_slice).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Runtime snapshot accepted {mode} universal slices")
            for arch, cpu, subtype, cpu_arg in (("arm64", 0x0100000c, 0, "0x0100000c"),
                                                ("x86_64", 0x01000007, 3, "0x01000007")):
                if not any(struct.unpack_from(">II", runtime_bytes, 8 + i * 20) == (cpu, subtype)
                           for i in range(entries)):
                    continue
                cross_runtime = root / f"clang-runtime-{arch}.a"
                run("/usr/bin/lipo", "-thin", arch, "-output", cross_runtime, runtime)
                succeeded, _, _ = map(int, run(library_probe, runtime, 0, 17, 0,
                                                cpu_arg, cross_runtime).stdout.split())
                if not succeeded:
                    raise RuntimeError(f"Runtime snapshot selected the wrong {arch} slice")
                run(witness_probe, "--check-names", cross_runtime, cpu_arg, "meo_unoccupied_runtime")
                cross_bytes = cross_runtime.read_bytes()
                position, index_data, empty_member = 8, None, None
                while position < len(cross_bytes):
                    member_size = int(cross_bytes[position + 48:position + 58])
                    name_size = int(cross_bytes[position + 3:position + 16])
                    object_offset = position + 60 + name_size
                    if position == 8:
                        index_data = object_offset
                    else:
                        load_position = object_offset + 32
                        has_symtab = False
                        for _ in range(struct.unpack_from("<I", cross_bytes, object_offset + 16)[0]):
                            kind, length = struct.unpack_from("<II", cross_bytes, load_position)
                            has_symtab |= kind == 2
                            load_position += length
                        if not has_symtab:
                            empty_member = position
                            break
                    position += 60 + member_size + (member_size & 1)
                if empty_member is not None and struct.unpack_from("<I", cross_bytes, index_data)[0]:
                    malformed = bytearray(cross_bytes)
                    struct.pack_into("<I", malformed, index_data + 8, empty_member)
                    bad_runtime = root / f"bad-runtime-{arch}-empty-index.a"
                    bad_runtime.write_bytes(malformed)
                    run(witness_probe, "--check-names", bad_runtime, cpu_arg,
                        "meo_unoccupied_runtime", status=1)
        else:
            runtime_slice.write_bytes(runtime_bytes)
        no_symtab_object = bytearray(witness_object.read_bytes())
        load_position = 32
        for _ in range(struct.unpack_from("<I", no_symtab_object, 16)[0]):
            kind, length = struct.unpack_from("<II", no_symtab_object, load_position)
            if kind == 2:
                struct.pack_into("<I", no_symtab_object, load_position, 0x1b)
                break
            load_position += length
        missing_symtab = root / "nonempty-no-symtab.o"
        missing_symtab.write_bytes(no_symtab_object)
        run(witness_probe, "--check-names", missing_symtab,
            "0x0100000c" if platform.machine().lower() == "arm64" else "0x01000007",
            "meo_unoccupied_runtime", status=1)
        thin_runtime = runtime_slice.read_bytes()
        index_bytes = int(thin_runtime[56:66])
        first_member = 8 + 60 + index_bytes + (index_bytes & 1)
        member_name_bytes = int(thin_runtime[first_member + 3:first_member + 16])
        object_start = first_member + 60 + member_name_bytes
        load_position = object_start + 32
        platforms = {}
        for _ in range(struct.unpack_from("<I", thin_runtime, object_start + 16)[0]):
            kind, length = struct.unpack_from("<II", thin_runtime, load_position)
            if kind == 0x32:
                platforms[struct.unpack_from("<I", thin_runtime, load_position + 8)[0]] = load_position
            load_position += length
        if 1 in platforms and 6 in platforms:
            for name, target, value in (("duplicate-macos", 6, 1), ("catalyst-only", 1, 6),
                                        ("unsupported", 6, 7)):
                malformed = bytearray(thin_runtime)
                struct.pack_into("<I", malformed, platforms[target] + 8, value)
                bad_runtime = root / f"bad-runtime-platform-{name}.a"
                bad_runtime.write_bytes(malformed)
                succeeded, _, _ = map(int, run(library_probe, bad_runtime, 0, 15, 0, runtime_slice).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Runtime snapshot accepted {name} platform metadata")
        succeeded, attempts, os_attempts = map(
            int, run(library_probe, runtime, 0, 15, 0, runtime_slice).stdout.split())
        if not succeeded or not attempts or not os_attempts:
            raise RuntimeError("Could not snapshot the selected compiler-runtime archive")
        succeeded, _, _ = map(int, run(library_probe, runtime, 0, 15, 0, runtime_slice,
                                        environment=dict(env, MEO_TEST_READ_EINTR="1")).stdout.split())
        if not succeeded:
            raise RuntimeError("Interrupted compiler runtime read was not retried")
        for failure in range(1, attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, runtime, failure, 15, 0, runtime_slice).stdout.split())
            if succeeded:
                raise RuntimeError(f"Compiler runtime allocation failure {failure} was not propagated")
        for failure in range(1, os_attempts + 1):
            succeeded, _, _ = map(int, run(library_probe, runtime, 0, 15, failure, runtime_slice).stdout.split())
            if succeeded:
                raise RuntimeError(f"Compiler runtime I/O failure {failure} was not propagated")
        replacement_runtime = root / "replacement-runtime.a"
        replacement_runtime.write_bytes(runtime_bytes)
        succeeded, _, _ = map(int, run(library_probe, replacement_runtime, 0, 16, 0).stdout.split())
        if not succeeded or replacement_runtime.read_bytes() != b"replaced":
            raise RuntimeError("Compiler runtime snapshot changed after replacing its source")
        if args.lld:
            static_source, static_object = root / "static-main.c", root / "static-main.o"
            static_image = root / "static-main"
            static_source.write_text("#include <stdint.h>\nextern int64_t add(int64_t, int64_t);\n"
                                     "int main(void) { return add(1,2) != 3; }\n", encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            succeeded, attempts = map(int, run(static_probe, archive, static_object, static_image,
                                                args.lld.absolute(), 0).stdout.split())
            if not succeeded or not attempts:
                raise RuntimeError("Could not link prepared and witnessed archive snapshot")
            run(static_image)
            naming_env = dict(env, MEO_TEST_NAME_MEMBERS="1")
            succeeded, naming_attempts = map(int, run(
                static_probe, archive, static_object, static_image, args.lld.absolute(), 0,
                environment=naming_env).stdout.split())
            if not succeeded:
                raise RuntimeError("Could not assign archive member identities")
            for failure in range(1, naming_attempts + 1):
                succeeded, _ = map(int, run(
                    static_probe, archive, static_object, static_image, args.lld.absolute(), failure,
                    environment=naming_env).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Archive naming allocation failure {failure} was not propagated")
            provider_scan_env = dict(env, MEO_TEST_PROVIDER_SCAN="1")
            succeeded, scan_attempts = map(int, run(
                static_probe, archive, static_object, static_image, args.lld.absolute(), 0,
                environment=provider_scan_env).stdout.split())
            if not succeeded:
                raise RuntimeError("Could not inspect the selected provider member")
            for failure in range(1, scan_attempts + 1):
                succeeded, _ = map(int, run(
                    static_probe, archive, static_object, static_image, args.lld.absolute(), failure,
                    environment=provider_scan_env).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Provider scan allocation failure {failure} was not propagated")
            uncalled_env = dict(env, MEO_TEST_STATIC_UNCALLED="1")
            succeeded, uncalled_attempts = map(int, run(
                static_probe, archive, static_object, static_image, args.lld.absolute(), 0,
                environment=uncalled_env).stdout.split())
            if not succeeded:
                raise RuntimeError("Strong object reference was not prepared as a static provider")
            run(static_image)
            for failure in range(1, uncalled_attempts + 1):
                succeeded, _ = map(int, run(
                    static_probe, archive, static_object, static_image, args.lld.absolute(), failure,
                    environment=uncalled_env).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Static reference allocation failure {failure} was not propagated")
            static_source.write_text(
                "#include <stdint.h>\nextern int64_t add(int64_t, int64_t) "
                "__attribute__((weak_import));\n"
                "int main(void) { return add ? add(1,2) != 3 : 0; }\n", encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            succeeded, _ = map(int, run(
                static_probe, archive, static_object, static_image, args.lld.absolute(), 0,
                environment=uncalled_env).stdout.split())
            if succeeded:
                raise RuntimeError("Weak-only reference incorrectly forced a static provider")
            static_source.write_text("#include <stdint.h>\nextern int64_t add(int64_t, int64_t);\n"
                                     "int main(void) { return add(1,2) != 3; }\n", encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            for failure in range(1, attempts + 1):
                succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                            args.lld.absolute(), failure).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Static archive allocation failure {failure} was not propagated")
            static_source.write_text(
                "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b+1; }\n"
                "int main(void) { return add(1,2) != 4; }\n", encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                        args.lld.absolute(), 0).stdout.split())
            if succeeded:
                raise RuntimeError("Static witness accepted a competing object provider")
            static_source.write_text(
                "#include <stdint.h>\nextern int64_t add(int64_t, int64_t);\n"
                "__attribute__((used)) static int meo_witness_000102030405060708090a0b0c0d0e0f(void) "
                "{ return 0; }\nint main(void) { return add(1,2) != 3; }\n", encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                        args.lld.absolute(), 0).stdout.split())
            if succeeded:
                raise RuntimeError("Static witness accepted a name collision in an object snapshot")
            malformed_object = root / "static-malformed.o"
            malformed_object.write_bytes(static_object.read_bytes()[:32])
            succeeded, _ = map(int, run(static_probe, archive, malformed_object, static_image,
                                        args.lld.absolute(), 0).stdout.split())
            if succeeded:
                raise RuntimeError("Static witness accepted a malformed object snapshot")
            static_second_object, static_second_archive = root / "static-second.o", root / "static-second.a"
            run(clang, "-c", second_source, "-o", static_second_object)
            run("ar", "rcs", static_second_archive, static_second_object)
            static_source.write_text(
                "#include <stdint.h>\nextern int64_t add(int64_t, int64_t), subtract(int64_t, int64_t);\n"
                "int main(void) { return add(1,2) != 3 || subtract(2,1) != 1; }\n", encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            succeeded, attempts = map(int, run(static_probe, archive, static_object, static_image,
                                                args.lld.absolute(), 0, static_second_archive).stdout.split())
            if not succeeded:
                raise RuntimeError("Could not verify providers from multiple archive snapshots")
            run(static_image)
            succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                        args.lld.absolute(), 0, static_second_archive,
                                        environment=dict(env, MEO_TEST_REPEAT_WITNESS="1")).stdout.split())
            if succeeded:
                raise RuntimeError("Static archive preparation accepted duplicate witness names")
            for failure in range(1, attempts + 1):
                succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                            args.lld.absolute(), failure, static_second_archive).stdout.split())
                if succeeded:
                    raise RuntimeError(f"Multiple archive allocation failure {failure} was not propagated")
            collision_source, collision_object = root / "static-collision.c", root / "static-collision.o"
            collision_archive = root / "static-collision.a"
            collision_source.write_text(
                "__attribute__((used)) static int meo_witness_000102030405060708090a0b0c0d0e0f(void) "
                "{ return 0; }\n", encoding="utf-8")
            run(clang, "-c", collision_source, "-o", collision_object)
            run("ar", "rcs", collision_archive, static_second_object, collision_object)
            succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                        args.lld.absolute(), 0, collision_archive).stdout.split())
            if succeeded:
                raise RuntimeError("Static witness accepted a collision in another archive snapshot")
            sdk = Path(run("/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path").stdout.strip())
            system_stub = sdk / "usr" / "lib" / "libSystem.tbd"
            static_source.write_text(
                "#include <stdint.h>\nextern int64_t add(int64_t, int64_t);\n"
                "extern int64_t __absvdi2(int64_t);\n"
                "int main(void) { return add(1,2) != 3 || __absvdi2(-7) != 7; }\n",
                encoding="utf-8")
            run(clang, "-c", static_source, "-o", static_object)
            succeeded, attempts = map(int, run(static_probe, archive, static_object, static_image,
                                                args.lld.absolute(), 0, runtime, system_stub).stdout.split())
            if not succeeded:
                raise RuntimeError("Could not link the checked compiler-runtime snapshot")
            run(static_image)
            if "___absvdi2" not in run("/usr/bin/nm", static_image).stdout:
                raise RuntimeError("Linked image did not use the streamed compiler-runtime archive")
            succeeded, _ = map(int, run(static_probe, archive, static_object, static_image,
                                        args.lld.absolute(), 0, collision_archive, system_stub).stdout.split())
            if succeeded:
                raise RuntimeError("Static witness accepted a compiler-runtime archive collision")
        mixed_c, mixed_image = root / "mixed-snapshot.c", root / "mixed-snapshot"
        mixed_c.write_text("#include <stdint.h>\n#include <stdio.h>\n"
                           "extern int64_t add(int64_t, int64_t), subtract(int64_t, int64_t);\n"
                           "void *anchor = (void *)&subtract;\n"
                           'int main(void) { printf("%lld %lld\\n", (long long)add(1,2), '
                           "(long long)subtract(2,1)); return 0; }\n", encoding="utf-8")
        run(clang, mixed_c, archive, "-Wl,-U,_subtract", "-Wl,-headerpad,0x1000", "-o", mixed_image)
        system_sdk = run("/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-path").stdout.strip()
        binding = run(library_probe, archive, 0, 13, 0, second_library, mixed_image, system_sdk)
        succeeded, _, _ = map(int, binding.stdout.split())
        if not succeeded:
            raise RuntimeError(f"Could not bind mixed static and dylib providers: {binding.stderr}")
        run("/usr/bin/codesign", "--force", "--sign", "-", mixed_image)
        if run(mixed_image).stdout != "3 1\n":
            raise RuntimeError("Mixed static and dylib providers produced incorrect output")
        mixed_c.write_text(mixed_c.read_text(encoding="utf-8").replace(
            "void *anchor = (void *)&subtract;", "void *anchors[] = {(void *)&add, (void *)&subtract};"),
            encoding="utf-8")
        run(clang, mixed_c, "-Wl,-U,_add", "-Wl,-U,_subtract",
            "-Wl,-headerpad,0x1000", "-o", mixed_image)
        succeeded, _, _ = map(int, run(library_probe, archive, 0, 13, 0, second_library, mixed_image, system_sdk).stdout.split())
        if succeeded:
            raise RuntimeError("Mixed provider binding accepted a dynamic import for a static provider")
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", providers[0],
            "--native-lib", providers[0], source, generated)
        generated.write_text("preserved", encoding="utf-8")
        previous_binary = executable.read_bytes()
        command_offsets = {}
        position = 32
        for _ in range(struct.unpack_from("<I", previous_binary, 16)[0]):
            kind, length = struct.unpack_from("<II", previous_binary, position)
            command_offsets.setdefault(kind, []).append(position)
            position += length
        bad_dependency = bytearray(previous_binary)
        expected_name = str(providers[0]).encode()
        for position in command_offsets[0xc]:
            offset = position + struct.unpack_from("<I", bad_dependency, position + 8)[0]
            if bad_dependency[offset:offset + len(expected_name) + 1] == expected_name + b"\0":
                bad_dependency[offset] ^= 1
                break
        else:
            raise RuntimeError("Linked image did not record the provider install name")
        fixup_command = command_offsets[0x80000034][0]
        fixup_offset = struct.unpack_from("<I", previous_binary, fixup_command + 8)[0]
        bad_import = bytearray(previous_binary)
        wrong_provider = bytearray(previous_binary)
        imports, strings, count = struct.unpack_from("<III", bad_import, fixup_offset + 8)
        for index in range(count):
            entry_offset = fixup_offset + imports + index * 4
            entry = struct.unpack_from("<I", bad_import, entry_offset)[0]
            name_offset = fixup_offset + strings + (entry >> 9)
            if bad_import[name_offset:name_offset + 5] == b"_add\0":
                add_index = index
                struct.pack_into("<I", bad_import, entry_offset, (entry & ~0xff) | 0xff)
                struct.pack_into("<I", wrong_provider, entry_offset,
                                 (entry & ~0xff) | (2 if (entry & 0xff) != 2 else 1))
                break
        else:
            raise RuntimeError("Linked image did not record the add import")
        bad_addend = bytearray(previous_binary)
        starts = fixup_offset + struct.unpack_from("<I", bad_addend, fixup_offset + 4)[0]
        found_addend = False
        for index, segment_command in enumerate(command_offsets[0x19]):
            segment_info = struct.unpack_from("<I", bad_addend, starts + 4 + index * 4)[0]
            if not segment_info:
                continue
            info = starts + segment_info
            page_size = struct.unpack_from("<H", bad_addend, info + 4)[0]
            page_count = struct.unpack_from("<H", bad_addend, info + 20)[0]
            file_offset = struct.unpack_from("<Q", bad_addend, segment_command + 40)[0]
            for page in range(page_count):
                start = struct.unpack_from("<H", bad_addend, info + 22 + page * 2)[0]
                if start == 0xffff:
                    continue
                position = file_offset + page * page_size + start
                while True:
                    value = struct.unpack_from("<Q", bad_addend, position)[0]
                    if value >> 63 and value & 0xffffff == add_index:
                        struct.pack_into("<Q", bad_addend, position, value | (1 << 24))
                        found_addend = True
                        break
                    next_offset = (value >> 51) & 0xfff
                    if not next_offset:
                        break
                    position += next_offset * 4
                if found_addend:
                    break
            if found_addend:
                break
        if not found_addend:
            raise RuntimeError("Linked image did not bind the add import")
        bad_segment_address = bytearray(previous_binary)
        address = struct.unpack_from("<Q", bad_segment_address, segment_command + 24)[0]
        struct.pack_into("<Q", bad_segment_address, segment_command + 24, address + page_size)
        bad_segment_protection = bytearray(previous_binary)
        struct.pack_into("<I", bad_segment_protection, segment_command + 60, 0)
        bad_platform = bytearray(previous_binary)
        struct.pack_into("<I", bad_platform, command_offsets[0x32][0] + 8, 2)
        bad_namespace = bytearray(previous_binary)
        flags = struct.unpack_from("<I", bad_namespace, 24)[0]
        struct.pack_into("<I", bad_namespace, 24, (flags & ~0x80) | 0x100)
        fake = root / "fake-linker"
        fake.write_text(
            f"#!{sys.executable}\n"
            "import os, pathlib, shutil, sys\n"
            f"if '-c' in sys.argv: os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n"
            "shutil.copyfile(os.environ['MEO_TEST_IMAGE'], sys.argv[sys.argv.index('-o') + 1])\n",
            encoding="utf-8")
        fake.chmod(0o755)
        original_image = root / "existing-linked-image"
        original_image.write_bytes(previous_binary)
        succeeded, _, _ = map(int, run(library_probe, providers[0], 0, 1, 0, original_image).stdout.split())
        if not succeeded:
            raise RuntimeError("Native image verifier rejected the valid image")
        run(compiler, "--c-header", header, "--native-lib", providers[0], source,
            status=1, contains="could not bind validated macOS native imports",
            environment=dict(env, MEO_CLANG=str(fake), MEO_TEST_IMAGE=str(original_image)))
        if executable.read_bytes() != previous_binary:
            raise RuntimeError("Rejected deferred link replaced existing output")
        for image in (bad_dependency, bad_import, wrong_provider, bad_addend, bad_segment_address,
                      bad_segment_protection, bad_platform, bad_namespace):
            forged = root / "forged-image"
            forged.write_bytes(image)
            succeeded, _, _ = map(int, run(library_probe, providers[0], 0, 1, 0, forged).stdout.split())
            if succeeded:
                raise RuntimeError("Native image verifier accepted a forged image")
            if executable.read_bytes() != previous_binary:
                raise RuntimeError("Invalid native executable replaced existing output")
        fake.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            f"if '-c' in sys.argv: os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n"
            "sys.exit(1)\n", encoding="utf-8")
        run(compiler, unsafe, "--c-header", header, "--native-lib", providers[0], source,
            status=1, contains="native linking failed while preparing deferred imports with Clang",
            environment=dict(env, MEO_CLANG=str(fake)))
        if executable.read_bytes() != previous_binary:
            raise RuntimeError("Unsupported native backend replaced executable output")
        run(compiler, unsafe, "--c-header", header, "--native-lib", providers[0],
            "--native-lib", providers[1], source, status=1, contains="multiple explicitly supplied")
        if executable.read_bytes() != previous_binary:
            raise RuntimeError("Duplicate native providers replaced executable output")
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", providers[0],
            "--native-lib", providers[1], source, generated, status=1, contains="multiple explicitly supplied")
        missing_source, missing_library = root / "missing.c", root / "missing.dylib"
        missing_source.write_text("void other(void) {}\n", encoding="utf-8")
        run(clang, "-dynamiclib", "-o", missing_library, missing_source)
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", missing_library,
            source, generated, status=1, contains="no explicitly supplied")
        duplicate_name = root / "duplicate-name.dylib"
        run(clang, "-dynamiclib", f"-Wl,-install_name,{providers[0]}",
            "-o", duplicate_name, missing_source)
        run(compiler, unsafe, "--c-header", header, "--native-lib", providers[0],
            "--native-lib", duplicate_name, source, status=1, contains="same install name")
        if executable.read_bytes() != previous_binary:
            raise RuntimeError("Duplicate install name replaced executable output")
        data_source, data_library = root / "data.c", root / "data.dylib"
        data_source.write_text("long long add = 1;\n", encoding="utf-8")
        run(clang, "-dynamiclib", "-o", data_library, data_source)
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", data_library,
            source, generated, status=1, contains="not a function definition")
        reexport = root / "reexport.dylib"
        run(clang, "-dynamiclib", f"-Wl,-reexport_library,{providers[0]}",
            "-o", reexport, missing_source)
        run(compiler, "--emit-c", "--c-header", header, "--native-lib", reexport,
            source, generated, status=1, contains="malformed, unsupported, or incompatible")
        corrupt_library = root / "corrupt.dylib"
        data = bytearray(providers[0].read_bytes())
        data[4:8] = b"\0\0\0\0"
        bad_symbols = bytearray(providers[0].read_bytes())
        position = 32
        while struct.unpack_from("<I", bad_symbols, position)[0] != 2:
            position += struct.unpack_from("<I", bad_symbols, position + 4)[0]
        struct.pack_into("<I", bad_symbols, position + 8, 0xffffffff)
        for image in (data, data[:32], bad_symbols, b"\xca\xfe\xba\xbe\0\0\0\0"):
            corrupt_library.write_bytes(image)
            run(compiler, "--emit-c", "--c-header", header, "--native-lib", corrupt_library,
                source, generated, status=1, contains="malformed, unsupported, or incompatible")
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("Invalid native provider replaced generated output")
        probe = root / "header-allocation-probe"
        driver = ROOT / "driver"
        run(cc, "-std=c99", "-I", driver, "-o", probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_header_probe.c",
            driver / "native" / "macho64" / "native_macho_dylib.c",
            driver / "toolchain" / "clang_linux.c")
        succeeded, attempts = map(int, run(probe, header, 0).stdout.split())
        if not succeeded or not attempts:
            raise RuntimeError("Header allocation probe did not exercise a successful validation")
        for failure in range(1, attempts + 1):
            succeeded, _ = map(int, run(probe, header, failure).stdout.split())
            if succeeded:
                raise RuntimeError(f"Header allocation failure {failure} was not propagated")
        run(compiler, "--c-header", header, source, status=1,
            contains="require explicitly supplied native libraries")
        generated.write_text("preserved", encoding="utf-8")
        run(*command, status=1, contains="C header signature validation failed",
            environment=dict(env, MEO_CLANG=str(root / "missing-clang")))
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("Missing validation backend replaced generated output")
        for corruption in ("wrong-architecture", "truncated"):
            backend = root / "corrupt-backend"
            backend.write_text(
                f"#!{sys.executable}\n"
                "import pathlib, subprocess, sys\n"
                f"result = subprocess.run([{str(clang)!r}] + sys.argv[1:])\n"
                "if result.returncode == 0 and '-c' in sys.argv:\n"
                "    path = pathlib.Path(sys.argv[sys.argv.index('-o') + 1])\n"
                "    data = bytearray(path.read_bytes())\n"
                + ("    data[4:8] = b'\\x00\\x00\\x00\\x00'\n" if corruption == "wrong-architecture"
                   else "    data = data[:32]\n")
                + "    path.write_bytes(data)\n"
                  "sys.exit(result.returncode)\n", encoding="utf-8")
            backend.chmod(0o755)
            run(*command, status=1, contains="C header external linkage validation failed",
                environment=dict(env, MEO_CLANG=str(backend)))
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"{corruption} validation object replaced generated output")
        run(compiler, "--emit-c", "--c-header", headers / "missing.h", source, generated,
            status=1, contains="could not read supplied C header")
        run(*command, status=1, contains="could not prepare",
            environment=dict(env, TMPDIR=str(root / "missing-directory")))
        if generated.read_text(encoding="utf-8") != "preserved":
            raise RuntimeError("Validation setup failure replaced generated output")

        source.write_text(DECLARATIONS + """\
void main() {
    CPoint pointValue = CPoint(40, 100);
    unsafe { point_update(pointValue, pointValue); print(point_read(pointValue)); }
    print(pointValue.yValue);
    CMeasure measure = CMeasure(100, 1.0);
    unsafe { measure_bridge(measure, measure); }
    print(measure == CMeasure(103, 1.5));
}
""", encoding="utf-8")
        for invalid in (
            HEADER.replace("int x;", "float x;"),
            HEADER.replace("int x; int64_t y;", "int64_t y; int x;"),
            HEADER.replace("const struct CPoint *);", "struct CPoint *);", 1),
        ):
            header.write_text(invalid, encoding="utf-8")
            run(*command, status=1, contains="C header signature validation failed")
            if generated.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("Invalid struct header replaced generated output")
        header.write_text(HEADER, encoding="utf-8")
        run(*command)
        provider, bridge = root / "provider.c", root / "bridge.c"
        library, manual = root / "provider.dylib", root / "manual"
        provider.write_text(PROVIDER, encoding="utf-8")
        bridge.write_text(BRIDGE, encoding="utf-8")
        run(clang, "-std=c99", "-dynamiclib", "-I", headers, "-o", library, provider, bridge)
        run(cc, "-std=c99", "-o", manual, generated, library, "-lm")
        if run(manual).stdout != "42\n42\ntrue\n":
            raise RuntimeError("Manually linked dylib bridge produced incorrect output")
        run(compiler, "--c-header", header, "--native-lib", library, source)
        if run(executable).stdout != "42\n42\ntrue\n":
            raise RuntimeError("Native dylib bridge source build produced incorrect output")
        helper_library = root / "helper-bridge.dylib"
        run(cc, "-std=c99", "-dynamiclib", "-I", headers, "-o", helper_library, provider, bridge)
        run(compiler, unsafe, "--c-header", header, "--native-lib", helper_library, source)
        if run(executable).stdout != "42\n42\ntrue\n":
            raise RuntimeError("C-compiler dylib bridge source build produced incorrect output")
        run(clang, "-std=c99", "-o", manual, generated, helper_library, "-lm")
        if run(manual).stdout != "42\n42\ntrue\n":
            raise RuntimeError("Clang caller and C-compiler dylib bridge produced incorrect output")
        if (root / "injected").exists():
            raise RuntimeError("Header path was interpreted by a shell")
        print("PASS macOS native header checks, provider validation, and dylib source builds")
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_integer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_integer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_cstring_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_c_integer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_value_tests.py"),
                    "--compiler", str(compiler), "--cc", str(clang)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_struct_nested_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_typed_pointer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    # Match the larger timeout used for the scalar/pointer matrix on Linux.
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_scalar_pointer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=1200)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/resources/native_resource_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_owned_out_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/resources/native_release_status_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    # This suite builds many application and library variants with allocation sweeps.
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/resources/native_transfer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=1200)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_opaque_pointer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_borrowed_string_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_buffer_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_view_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_owner_returns_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_type_capability_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)
    subprocess.run([sys.executable, str(ROOT / "tests" / "interop/providers/native_scratch_tests.py"),
                    "--compiler", str(compiler), "--cc", str(cc)],
                   env=dict(os.environ, MEO_CLANG=str(clang)), check=True, timeout=300)


if __name__ == "__main__":
    main()
