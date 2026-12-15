#!/usr/bin/env python3
"""Verify Linux relocatable provider-origin witnesses."""

import argparse
import os
from pathlib import Path
import random
import struct
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    cc = args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="vo4-linux-native-origin-") as directory:
        root = Path(directory)
        probe = root / "probe"

        def run(*command):
            return subprocess.run([str(x) for x in command], cwd=root, check=True,
                                  capture_output=True, text=True, timeout=30)

        flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-no-pie"] if args.asan else []
        run(cc, "-std=c99", *flags, "-I", ROOT / "compiler" / "src" / "driver", "-o", probe,
            ROOT / "tests" / "fixtures" / "linux_native_origin_probe.c")
        alias = "__vo4_test_origin_"
        marker = b"vo4-origin-marker-0123456789abcd"
        for symbol, definition, caller_source, main, expected, verified in (
            ("foo", "__attribute__((weak)) long foo(long x) { return x + 41; }\n",
             "extern long foo(long); long vo4_call(void) { return foo(1); }\n",
             "#include <stdio.h>\nextern long foo(long), __vo4_test_origin_0(long);\n"
             "int main(void) { return !stdout || foo(1) != 42 || foo != __vo4_test_origin_0; }\n", 0, 1),
            ("_start", "__attribute__((weak)) void _start(void) {}\n",
             "extern void _start(void); void (*vo4_reference)(void) = _start;\n",
             "extern void _start(void), __vo4_test_origin_0(void);\n"
             "int main(void) { return _start == __vo4_test_origin_0; }\n", 0, 0),
        ):
            provider, caller = root / "provider.c", root / "caller.c"
            obj, archive, partial, marked, executable = (
                root / "provider.o", root / "provider.a", root / "partial.o",
                root / "marked.o", root / "executable")
            provider.write_text(definition, encoding="utf-8")
            caller.write_text(caller_source, encoding="utf-8")
            run(cc, "-c", "-o", obj, provider)
            run("ar", "rcs", archive, obj)
            run(cc, "-r", "-o", partial, caller, archive)
            result = run(probe, partial, marked, symbol, alias, 0)
            ok, attempts = map(int, result.stdout.split())
            if not ok or attempts < 2:
                raise RuntimeError(f"Could not mark {symbol}: {result.stderr}")
            verifier = root / "verify.c"
            verifier.write_text(main, encoding="utf-8")
            witness = root / "witness.s"
            witness.write_text(".data\n.balign 8\n.byte " + ",".join(str(x) for x in marker) +
                               f"\n.quad {symbol}\n.quad {alias}0\n.byte " +
                               ",".join(str(x ^ 255) for x in marker) + "\n", encoding="utf-8")
            run(cc, "-o", executable, marked, verifier, witness)
            if run(executable).returncode != expected:
                raise RuntimeError(f"Wrong provider identity for {symbol}")
            actual = int(run(probe, "--verify", executable, marker.decode("ascii")).stdout)
            if actual != verified:
                raise RuntimeError(f"Incorrect linked origin verification for {symbol}: {actual}")
            damaged = root / "damaged"
            contents = executable.read_bytes()
            damaged.write_bytes(contents.replace(marker, b"x" * len(marker)))
            if int(run(probe, "--verify", damaged, marker.decode("ascii")).stdout):
                raise RuntimeError("Missing linked origin marker was accepted")
            randomizer = random.Random(0)
            for _ in range(40):
                mutated = bytearray(contents)
                position = randomizer.randrange(len(mutated))
                mutated[position] ^= 1 << randomizer.randrange(8)
                damaged.write_bytes(mutated)
                run(probe, "--verify", damaged, marker.decode("ascii"))
            if verified:
                data = bytearray(contents)
                marker_at = data.index(marker)
                elf_type = struct.unpack_from("<H", data, 16)[0]
                phoff = struct.unpack_from("<Q", data, 32)[0]
                phsize, phnum = struct.unpack_from("<HH", data, 54)
                segments = [struct.unpack_from("<IIQQQQQQ", data, phoff + i * phsize)
                            for i in range(phnum)]
                load = next(p for p in segments if p[0] == 1 and
                            p[2] <= marker_at and marker_at + 80 <= p[2] + p[5])
                record_address = load[3] + marker_at - load[2] + 32
                if elf_type == 2:
                    struct.pack_into("<Q", data, marker_at + 32,
                                     struct.unpack_from("<Q", data, marker_at + 32)[0] ^ 1)
                else:
                    dynamic = next(p for p in segments if p[0] == 2)
                    tags = {}
                    for at in range(dynamic[2], dynamic[2] + dynamic[5], 16):
                        tag, value = struct.unpack_from("<QQ", data, at)
                        if not tag:
                            break
                        tags[tag] = value
                    rela = next(p for p in segments if p[0] == 1 and
                                p[3] <= tags[7] and tags[7] + tags[8] <= p[3] + p[5])
                    offset = rela[2] + tags[7] - rela[3]
                    relocation = next(at for at in range(offset, offset + tags[8], 24)
                                      if struct.unpack_from("<Q", data, at)[0] == record_address)
                    struct.pack_into("<Q", data, relocation + 16,
                                     struct.unpack_from("<Q", data, relocation + 16)[0] ^ 1)
                damaged.write_bytes(data)
                if int(run(probe, "--verify", damaged, marker.decode("ascii")).stdout):
                    raise RuntimeError("Modified provider address was accepted")
            for failure in range(1, attempts + 1):
                if int(run(probe, partial, marked, symbol, alias, failure).stdout.split()[0]):
                    raise RuntimeError(f"Origin allocation failure {failure} was not propagated")
            if int(run(probe, partial, marked, "missing", alias, 0).stdout.split()[0]):
                raise RuntimeError("Missing origin was accepted")
            if int(run(probe, marked, marked, symbol, alias, 0).stdout.split()[0]):
                raise RuntimeError("Duplicate origin alias was accepted")
            truncated = root / "truncated.o"
            truncated.write_bytes(partial.read_bytes()[:64])
            if int(run(probe, truncated, marked, symbol, alias, 0).stdout.split()[0]):
                raise RuntimeError("Truncated origin object was accepted")

        provider, caller = root / "shared-provider.c", root / "shared-caller.c"
        obj, archive, partial, marked, shared = (root / "shared-provider.o", root / "shared-provider.a",
                                                  root / "shared-partial.o", root / "shared-marked.o",
                                                  root / "origin.so")
        provider.write_text("long foo(long x) { return x + 41; }\n", encoding="utf-8")
        caller.write_text("extern long foo(long); long vo4_call(void) { return foo(1); }\n", encoding="utf-8")
        run(cc, "-fPIC", "-c", "-o", obj, provider)
        run("ar", "rcs", archive, obj)
        run(cc, "-fPIC", "-r", "-o", partial, caller, archive)
        if not int(run(probe, partial, marked, "foo", alias, 0).stdout.split()[0]):
            raise RuntimeError("Could not mark shared-library provider")
        witness.write_text(".data\n.balign 8\n.byte " + ",".join(str(x) for x in marker) +
                           f"\n.quad foo\n.quad {alias}0\n.byte " +
                           ",".join(str(x ^ 255) for x in marker) + "\n", encoding="utf-8")
        run(cc, "-shared", "-fPIC", "-Wl,-Bsymbolic", "-o", shared, marked, witness)
        if int(run(probe, "--verify", shared, marker.decode("ascii")).stdout) != 1:
            raise RuntimeError("Could not verify shared-library provider witness")

        image = bytearray(shared.read_bytes())
        phoff = struct.unpack_from("<Q", image, 32)[0]
        phsize, phnum = struct.unpack_from("<HH", image, 54)
        segments = [struct.unpack_from("<IIQQQQQQ", image, phoff + i * phsize)
                    for i in range(phnum)]

        def file_offset(address, length):
            segment = next(p for p in segments if p[0] == 1 and p[3] <= address
                           and address + length <= p[3] + p[5])
            return segment[2] + address - segment[3]

        dynamic = next(p for p in segments if p[0] == 2)
        entries = {}
        for at in range(dynamic[2], dynamic[2] + dynamic[5], 16):
            tag, value = struct.unpack_from("<QQ", image, at)
            if not tag:
                break
            entries[tag] = (at, value)
        marker_at = image.index(marker)
        segment = next(p for p in segments if p[0] == 1 and
                       p[2] <= marker_at and marker_at + 80 <= p[2] + p[5])
        record_address = segment[3] + marker_at - segment[2] + 32
        rela = file_offset(entries[7][1], entries[8][1])
        witness_relocations = [at for at in range(rela, rela + entries[8][1], 24)
                               if record_address <= struct.unpack_from("<Q", image, at)[0]
                               < record_address + 16]
        symbolic_relocations = [at for at in witness_relocations
                                if struct.unpack_from("<Q", image, at + 8)[0] >> 32]
        if symbolic_relocations:
            relocation = symbolic_relocations[0]
            symbol_index = struct.unpack_from("<Q", image, relocation + 8)[0] >> 32
            symbols = file_offset(entries[6][1], (symbol_index + 1) * 24)
            hash_offset = file_offset(entries[4][1], 8)
            for name, position, fmt, value in (
                ("symbolic flag", entries[16][0], "<Q", 0x70000000),
                ("undefined provider", symbols + symbol_index * 24 + 6, "<H", 0),
                ("provider address", symbols + symbol_index * 24 + 8, "<Q", 0),
                ("symbol count", hash_offset + 4, "<I", symbol_index),
                ("relocation addend", relocation + 16, "<Q", 1),
            ):
                mutated = bytearray(image)
                struct.pack_into(fmt, mutated, position, value)
                damaged = root / "damaged-symbolic"
                damaged.write_bytes(mutated)
                if int(run(probe, "--verify", damaged, marker.decode("ascii")).stdout):
                    raise RuntimeError(f"Incorrect symbolic provider accepted with damaged {name}")
        first = "libabcdefghijklmno.so"
        second = "libsecondprovider.so"
        (root / "first.c").write_text("int foo(void) { return 42; }\nint force_a(void) { return 1; }\n")
        (root / "second.c").write_text("int bar(void) { return 2; }\n")
        (root / "caller.c").write_text(
            "int force_a(void); int bar(void);\n"
            "int foo(void) { return 111; }\n"
            "int main(void) { return foo() != 111 || force_a() != 1 || bar() != 2; }\n"
        )
        for source, name in (("first.c", first), ("second.c", second)):
            run(cc, "-shared", "-fPIC", f"-Wl,-soname={name}",
                "-o", root / name, root / source)
        linked = root / "needed"
        run(cc, "-o", linked, root / "caller.c", root / first, root / second)
        subprocess.run([str(linked)], check=True, cwd=root,
                       env=dict(os.environ, LD_LIBRARY_PATH=str(root)), timeout=30)

        def check_needed(path, names, expected):
            actual = int(run(probe, "--needed", path, *names).stdout)
            if actual != expected:
                raise RuntimeError(f"Incorrect dependency verification for {names}: {actual}")

        check_needed(linked, [], 1)
        check_needed(linked, [first, second], 1)
        check_needed(linked, [first, "missing.so"], 0)
        check_needed(linked, [first, first], 0)

        def dependency_layout(image):
            phoff = struct.unpack_from("<Q", image, 32)[0]
            stride, phnum = struct.unpack_from("<HH", image, 54)
            headers = [phoff + i * stride for i in range(phnum)]
            dynamic = next(h for h in headers if struct.unpack_from("<I", image, h)[0] == 2)
            dynamic_offset = struct.unpack_from("<Q", image, dynamic + 8)[0]
            dynamic_size = struct.unpack_from("<Q", image, dynamic + 32)[0]
            entries = []
            for pos in range(dynamic_offset, dynamic_offset + dynamic_size, 16):
                tag, value = struct.unpack_from("<QQ", image, pos)
                if not tag:
                    break
                entries.append((pos, tag, value))
            straddr = next(value for _, tag, value in entries if tag == 5)
            strsize = next(value for _, tag, value in entries if tag == 10)
            load = next(h for h in headers if struct.unpack_from("<I", image, h)[0] == 1
                        and struct.unpack_from("<Q", image, h + 16)[0] <= straddr
                        and straddr + strsize <= struct.unpack_from("<Q", image, h + 16)[0]
                        + struct.unpack_from("<Q", image, h + 32)[0])
            strings = (struct.unpack_from("<Q", image, load + 8)[0] + straddr
                       - struct.unpack_from("<Q", image, load + 16)[0])
            return headers, dynamic, entries, straddr, strsize, strings

        no_soname = root / "no-soname.so"
        no_soname_caller = root / "no-soname-caller.c"
        no_soname_caller.write_text("int foo(void); int main(void) { return foo() != 42; }\n")
        run(cc, "-shared", "-fPIC", "-o", no_soname, root / "first.c")
        descriptor = os.open(no_soname, os.O_RDONLY)
        try:
            no_soname_linked = root / "no-soname-linked"
            mode = "binary" if cc.name == "tcc" else "none"
            subprocess.run([str(cc), "-o", str(no_soname_linked), str(no_soname_caller),
                            "-x", mode, f"/proc/self/fd/{descriptor}", "-x", "none"],
                           check=True, cwd=root, pass_fds=(descriptor,),
                           capture_output=True, text=True, timeout=30)
            no_soname_image = no_soname_linked.read_bytes()
            _, _, entries, _, _, strings = dependency_layout(no_soname_image)
            names = [no_soname_image[strings + value:
                                     no_soname_image.index(b"\0", strings + value)]
                     for _, tag, value in entries if tag == 1]
            transient = any(name.startswith((b"/proc/self/fd/", b"/dev/fd/")) for name in names)
            check_needed(no_soname_linked, [], int(not transient))
            check_needed(no_soname_linked, [f"/proc/self/fd/{descriptor}"], 0)
        finally:
            os.close(descriptor)
        image = linked.read_bytes()
        headers, dynamic, entries, straddr, strsize, strings = dependency_layout(image)
        needed_entries = [(pos, value) for pos, tag, value in entries if tag == 1]
        first_entry = next(pos for pos, value in needed_entries
                           if image[strings + value:strings + value + len(first) + 1]
                           == first.encode() + b"\0")
        second_entry = next(pos for pos, value in needed_entries
                            if image[strings + value:strings + value + len(second) + 1]
                            == second.encode() + b"\0")
        first_offset = struct.unpack_from("<Q", image, first_entry + 8)[0]
        damaged = root / "damaged-needed"

        def check_mutation(data, names=()):
            damaged.write_bytes(data)
            check_needed(damaged, names, 0)

        sectionless = bytearray(image)
        struct.pack_into("<Q", sectionless, 40, 0)
        struct.pack_into("<HHH", sectionless, 58, 0, 0, 0)
        damaged.write_bytes(sectionless)
        check_needed(damaged, [first, second], 1)
        for name in (b"/proc/self/fd/7\0", b"/dev/fd/7\0"):
            mutated = bytearray(image)
            mutated[strings + first_offset:strings + first_offset + len(name)] = name
            check_mutation(mutated)
        mutated = bytearray(image)
        struct.pack_into("<Q", mutated, first_entry + 8, strsize)
        check_mutation(mutated)
        mutated = bytearray(image)
        struct.pack_into("<Q", mutated, first_entry + 8, strsize - 1)
        mutated[strings + strsize - 1] = 65
        check_mutation(mutated)
        mutated = bytearray(image)
        struct.pack_into("<Q", mutated, second_entry + 8, first_offset)
        check_mutation(mutated, [first])
        mutated = bytearray(image)
        struct.pack_into("<Q", mutated, first_entry, 5)
        check_mutation(mutated)
        mutated = bytearray(image)
        strsize_entry = next(pos for pos, tag, _ in entries if tag == 10)
        struct.pack_into("<Q", mutated, strsize_entry, 2)
        check_mutation(mutated)
        mutated = bytearray(image)
        dynamic_offset = struct.unpack_from("<Q", image, dynamic + 8)[0]
        dynamic_size = struct.unpack_from("<Q", image, dynamic + 32)[0]
        for pos in range(dynamic_offset, dynamic_offset + dynamic_size, 16):
            if struct.unpack_from("<Q", mutated, pos)[0] == 0:
                struct.pack_into("<Q", mutated, pos, 21)
        check_mutation(mutated)
        mutated = bytearray(image)
        replacement = next(h for h in headers if struct.unpack_from("<I", image, h)[0] not in (1, 2, 3))
        struct.pack_into("<I", mutated, replacement, 1)
        struct.pack_into("<Q", mutated, replacement + 8, 0)
        struct.pack_into("<Q", mutated, replacement + 16, straddr + 1)
        struct.pack_into("<Q", mutated, replacement + 32, 1)
        struct.pack_into("<Q", mutated, replacement + 40, 1)
        check_mutation(mutated)
        mutated = bytearray(image)
        mutated[replacement:replacement + 56] = image[dynamic:dynamic + 56]
        check_mutation(mutated)
        mutated = bytearray(image)
        struct.pack_into("<I", mutated, dynamic, 0)
        check_mutation(mutated)
        print("PASS Linux provider-origin witnesses and allocation failures")


if __name__ == "__main__":
    main()
