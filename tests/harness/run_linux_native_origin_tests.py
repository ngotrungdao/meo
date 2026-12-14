#!/usr/bin/env python3
"""Verify Linux relocatable provider-origin witnesses."""

import argparse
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
        print("PASS Linux provider-origin witnesses and allocation failures")


if __name__ == "__main__":
    main()
