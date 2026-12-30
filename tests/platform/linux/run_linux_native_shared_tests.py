#!/usr/bin/env python3
"""Verify Linux shared-object provider inspection without loading libraries."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import ctypes
import random
import struct
import subprocess
import tempfile

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    cc = args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-linux-native-shared-") as directory:
        root = Path(directory)
        probe = root / "probe"

        def run(*command, check=True):
            return subprocess.run([str(x) for x in command], cwd=root, check=check,
                                  capture_output=True, text=True, timeout=30)

        flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-no-pie"] if args.asan else []
        run(cc, "-std=c99", *flags, "-I", ROOT / "driver", "-o", probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_archive_probe.c")

        def inspect(path, symbol="add"):
            result = run(probe, path, symbol, "shared", 0)
            return tuple(map(int, result.stdout.split()))[:2]

        def shared(name, text, *extra):
            source, library = root / f"{name}.c", root / f"{name}.so"
            source.write_text(text, encoding="utf-8")
            run(cc, "-shared", "-fPIC", *extra, "-o", library, source)
            return library

        for name, text, expected in (
            ("strong", "long add(long a, long b) { return a + b; }\n", (1, 1)),
            ("weak", "__attribute__((weak)) long add(long a, long b) { return a + b; }\n", (1, 1)),
            ("local", "static long add(long a, long b) { return a + b; }\n", (1, 0)),
            ("variable", "long add = 1;\n", (0, 0)),
            ("missing", "long other(void) { return 1; }\n", (1, 0)),
        ):
            library = shared(name, text)
            actual = inspect(library)
            if actual != expected:
                raise RuntimeError(f"{name}: expected {expected}, got {actual}")
        named = shared("named", "long add(long a,long b) { return a+b; }\n",
                       "-Wl,-soname=libnamed.so")
        named_data = named.read_bytes()
        named_phoff = struct.unpack_from("<Q", named_data, 32)[0]
        named_stride, named_count = struct.unpack_from("<HH", named_data, 54)
        named_dynamic = next(struct.unpack_from("<Q", named_data, named_phoff + i * named_stride + 8)[0]
                             for i in range(named_count)
                             if struct.unpack_from("<I", named_data, named_phoff + i * named_stride)[0] == 2)
        named_tags = {}
        for pos in range(named_dynamic, len(named_data) - 15, 16):
            tag = struct.unpack_from("<Q", named_data, pos)[0]
            if not tag:
                break
            named_tags[tag] = pos
        if 14 not in named_tags or 10 not in named_tags:
            raise RuntimeError("Named shared fixture is missing SONAME metadata")
        damaged = bytearray(named_data)
        struct.pack_into("<Q", damaged, named_tags[14] + 8,
                         struct.unpack_from("<Q", named_data, named_tags[10] + 8)[0])
        bad_soname = root / "bad-soname.so"
        bad_soname.write_bytes(damaged)
        if inspect(bad_soname)[0]:
            raise RuntimeError("Out-of-range shared SONAME was accepted")
        candidate = next(pos for tag, pos in named_tags.items() if tag not in
                         (4, 5, 6, 10, 11, 14, 0x6ffffef5, 0x6ffffff0, 0x6ffffffc, 0x6ffffffd))
        damaged = bytearray(named_data)
        struct.pack_into("<Q", damaged, candidate, 14)
        bad_soname.write_bytes(damaged)
        if inspect(bad_soname)[0]:
            raise RuntimeError("Duplicate shared SONAME was accepted")
        many = shared("many", "".join(f"long function_{i}(void) {{ return {i}; }}\n" for i in range(100)))
        for symbol in ("function_0", "function_49", "function_99"):
            if inspect(many, symbol) != (1, 1):
                raise RuntimeError(f"Hash lookup missed {symbol}")
        if inspect(many, "function_absent") != (1, 0):
            raise RuntimeError("Hash lookup invented a provider")
        marker = root / "loaded"
        constructor = shared("constructor", "#include <stdio.h>\n"
                             f'__attribute__((constructor)) static void init(void) {{ FILE *f = fopen("{marker}", "w"); '
                             "if (f) fclose(f); }\nlong add(long a,long b) { return a+b; }\n")
        if inspect(constructor) != (1, 1) or marker.exists():
            raise RuntimeError("Inspecting a shared object executed its constructor")
        basic = root / "strong.so"
        data = basic.read_bytes()
        for length in (0, 20, 63, 64):
            truncated = root / "truncated.so"
            truncated.write_bytes(data[:length])
            if inspect(truncated)[0]:
                raise RuntimeError(f"Truncated shared object of {length} bytes was accepted")
        for offset, value, fmt in ((18, 3, "<H"), (32, 0, "<Q"), (56, 0, "<H")):
            damaged = bytearray(data)
            struct.pack_into(fmt, damaged, offset, value)
            bad = root / "damaged.so"
            bad.write_bytes(damaged)
            if inspect(bad)[0]:
                raise RuntimeError(f"Malformed shared object at {offset} was accepted")
        sectionless = bytearray(data)
        struct.pack_into("<Q", sectionless, 40, 0)
        struct.pack_into("<HHH", sectionless, 58, 0, 0, 0)
        sectionless_path = root / "sectionless.so"
        sectionless_path.write_bytes(sectionless)
        if inspect(sectionless_path) != (1, 1) or ctypes.CDLL(str(sectionless_path)).add(1, 2) != 3:
            raise RuntimeError("Sectionless shared object was not recognized")
        phoff = struct.unpack_from("<Q", data, 32)[0]
        phsize, phnum = struct.unpack_from("<HH", data, 54)
        dynamic = next(struct.unpack_from("<Q", data, phoff + i * phsize + 8)[0]
                       for i in range(phnum) if struct.unpack_from("<I", data, phoff + i * phsize)[0] == 2)
        hashes = {}
        for pos in range(dynamic, len(data) - 15, 16):
            tag = struct.unpack_from("<Q", data, pos)[0]
            if tag in (4, 0x6ffffef5):
                hashes[tag] = pos
            if not tag:
                break
        if not hashes:
            raise RuntimeError("Shared fixture has no dynamic hash")
        pos = hashes.get(0x6ffffef5, hashes.get(4))
        damaged = bytearray(data)
        struct.pack_into("<Q", damaged, pos + 8, 0xffffffffffffffff)
        bad = root / "bad-hash.so"
        bad.write_bytes(damaged)
        if inspect(bad)[0]:
            raise RuntimeError("Out-of-range dynamic hash was accepted")
        if 0x6ffffef5 in hashes:
            address = struct.unpack_from("<Q", data, hashes[0x6ffffef5] + 8)[0]
            hash_offset = next(struct.unpack_from("<Q", data, phoff + i * phsize + 8)[0] +
                               address - struct.unpack_from("<Q", data, phoff + i * phsize + 16)[0]
                               for i in range(phnum)
                               if struct.unpack_from("<I", data, phoff + i * phsize)[0] == 1
                               and struct.unpack_from("<Q", data, phoff + i * phsize + 16)[0] <= address
                               < struct.unpack_from("<Q", data, phoff + i * phsize + 16)[0] +
                               struct.unpack_from("<Q", data, phoff + i * phsize + 32)[0])
            damaged = bytearray(data)
            struct.pack_into("<I", damaged, hash_offset + 8, 3)
            bad.write_bytes(damaged)
            if inspect(bad)[0]:
                raise RuntimeError("Invalid GNU hash bloom size was accepted")
        randomizer = random.Random(0)
        for _ in range(150):
            damaged = bytearray(data)
            pos = randomizer.randrange(len(damaged))
            damaged[pos] ^= 1 << randomizer.randrange(8)
            bad = root / "mutated.so"
            bad.write_bytes(damaged)
            inspect(bad)

        if args.cc.name == "gcc":
            hidden = shared("hidden", "__attribute__((visibility(\"hidden\"))) "
                            "long add(long a, long b) { return a + b; }\n")
            if inspect(hidden) != (1, 0):
                raise RuntimeError("Hidden function was mistaken for an exported provider")
            ifunc = shared("ifunc", "static long implementation(long a,long b) { return a+b; }\n"
                           "static void *resolve(void) { return implementation; }\n"
                           'long add(long,long) __attribute__((ifunc("resolve")));\n')
            if inspect(ifunc) != (1, 1):
                raise RuntimeError("Indirect function resolver was not recognized")
            for style in ("sysv", "gnu", "both"):
                library = shared(f"hash-{style}", "long add(long a, long b) { return a + b; }\n",
                                 f"-Wl,--hash-style={style}")
                if inspect(library) != (1, 1):
                    raise RuntimeError(f"{style} hash did not expose the function")
            executable_source, executable = root / "pie.c", root / "pie"
            executable_source.write_text("long add(long a,long b) { return a+b; }\n"
                                         "int main(void) { return 0; }\n", encoding="utf-8")
            run(cc, "-fPIE", "-pie", "-o", executable, executable_source)
            if inspect(executable)[0]:
                raise RuntimeError("PIE executable was mistaken for a shared library")
            versions = root / "versions.map"
            versions.write_text("OLD {};\nNEW {} OLD;\n", encoding="utf-8")
            versioned = shared("versioned",
                               "long old_add(long a,long b) { return a+b; }\n"
                               "long new_add(long a,long b) { return a+b; }\n"
                               '__asm__(".symver old_add,add@OLD");\n'
                               '__asm__(".symver new_add,add@@NEW");\n',
                               f"-Wl,--version-script={versions}")
            if inspect(versioned) != (1, 1):
                raise RuntimeError("Default versioned symbol was not found")
            versioned_data = bytearray(versioned.read_bytes())
            versioned_phoff = struct.unpack_from("<Q", versioned_data, 32)[0]
            versioned_phsize, versioned_phnum = struct.unpack_from("<HH", versioned_data, 54)
            versioned_dynamic = next(struct.unpack_from("<Q", versioned_data, versioned_phoff + i * versioned_phsize + 8)[0]
                                     for i in range(versioned_phnum)
                                     if struct.unpack_from("<I", versioned_data, versioned_phoff + i * versioned_phsize)[0] == 2)
            for pos in range(versioned_dynamic, len(versioned_data) - 15, 16):
                tag = struct.unpack_from("<Q", versioned_data, pos)[0]
                if tag == 0x6ffffffc:
                    struct.pack_into("<Q", versioned_data, pos + 8, 0xffffffffffffffff)
                    invalid_version = root / "invalid-version.so"
                    invalid_version.write_bytes(versioned_data)
                    if inspect(invalid_version)[0]:
                        raise RuntimeError("Invalid default-version definition was accepted")
                    break
                if not tag:
                    raise RuntimeError("Versioned fixture has no version definitions")
            hidden_version = shared("hidden-version",
                                    "long old_add(long a,long b) { return a+b; }\n"
                                    '__asm__(".symver old_add,add@OLD");\n',
                                    f"-Wl,--version-script={versions}")
            if inspect(hidden_version) != (1, 0):
                raise RuntimeError("Non-default version was mistaken for an unversioned provider")
            caller = root / "caller.c"
            caller.write_text("extern long add(long,long);\n"
                              "int main(void) { return add(1,2) != 3; }\n", encoding="utf-8")
            run(cc, "-o", root / "caller", caller, versioned)
            if run(cc, "-o", root / "caller", caller, hidden_version, check=False).returncode == 0:
                raise RuntimeError("C linker unexpectedly accepted a non-default-only version")
            libc = Path("/lib/x86_64-linux-gnu/libc.so.6")
            if libc.is_file() and (inspect(libc, "printf") != (1, 1) or inspect(libc, "strcmp") != (1, 1)):
                raise RuntimeError("System libc functions were not found")
        print("PASS Linux shared-object provider inspection and malformed-input tests")


if __name__ == "__main__":
    main()
