#!/usr/bin/env python3
"""Exercise the portable ELF archive inspector on Linux."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import random
import subprocess
import tempfile


ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--asan", action="store_true")
    args = parser.parse_args()
    cc = args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-linux-native-archive-") as directory:
        root = Path(directory)
        probe = root / "probe"

        def run(*command):
            return subprocess.run([str(x) for x in command], cwd=root, check=True,
                                  capture_output=True, text=True, timeout=30)

        flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-no-pie"] if args.asan else []
        boundary = root / "archive-boundary"
        driver = ROOT / "driver"
        run(cc, "-std=c99", *flags, "-I", driver, "-o", boundary,
            ROOT / "tests" / "interop/projects/providers/native_archive_boundary_probe.c",
            driver / "native" / "archive" / "native_archive.c")
        run(boundary)
        pe_boundary = root / "pe-boundary"
        run(cc, "-std=c99", *flags, "-I", driver, "-o", pe_boundary,
            ROOT / "tests" / "interop/providers/native/native_pe_boundary_probe.c",
            driver / "native" / "pe-x64" / "native_pe.c",
            driver / "common" / "native_symbols.c")
        run(pe_boundary)
        run(cc, "-std=c99", *flags, "-I", ROOT / "driver", "-o", probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_archive_probe.c")

        def inspect(path, symbol="add", kind="archive", fail_at=0):
            result = run(probe, path, symbol, kind, fail_at)
            return tuple(map(int, result.stdout.split()))

        def compile_object(name, source):
            (root / f"{name}.c").write_text(source, encoding="utf-8")
            run(cc, "-std=c99", "-c", "-o", root / f"{name}.o", root / f"{name}.c")
            return root / f"{name}.o"

        good = compile_object("good", "long add(long a, long b) { return a + b; }\n")
        weak = compile_object("weak", "__attribute__((weak)) long add(long a, long b) { return a + b; }\n")
        variable = compile_object("variable", "long add = 1;\n")
        for name, objects, expected in (
            ("good", [good], (1, 1)), ("weak", [weak], (1, 1)),
            ("variable", [variable], (0, 0)), ("duplicate", [good, weak], (0, 0)),
        ):
            archive = root / f"{name}.a"
            run("ar", "rcs", archive, *objects)
            actual = inspect(archive)
            if actual[:2] != expected:
                raise RuntimeError(f"{name}: expected {expected}, got {actual}")
        archive = root / "good.a"
        if inspect(archive, "absent")[:2] != (1, 0):
            raise RuntimeError("Unrelated symbols were reported as providers")
        if inspect(good, kind="object")[0] != 0 or inspect(good, "absent", "object")[0] != 1:
            raise RuntimeError("Runtime symbol collision detection failed")
        data = archive.read_bytes()
        for length in (0, 7, 8, 20, 67, len(data) - 1):
            malformed = root / "truncated.a"
            malformed.write_bytes(data[:length])
            if inspect(malformed)[0]:
                raise RuntimeError(f"Truncated archive of {length} bytes was accepted")
        object_start = data.find(b"\x7fELF")
        if object_start < 0:
            raise RuntimeError("Archive fixture does not contain an ELF object")
        for offset, replacement in ((72, b"\xff\xff\xff\xff"),
                                    (object_start + 18, b"\x03\x00")):
            damaged = bytearray(data)
            damaged[offset:offset + len(replacement)] = replacement
            malformed = root / "damaged.a"
            malformed.write_bytes(damaged)
            if inspect(malformed)[0]:
                raise RuntimeError(f"Invalid archive data at offset {offset} was accepted")
        rng = random.Random(0)
        for _ in range(40):
            damaged = bytearray(data)
            offset = rng.randrange(len(damaged))
            damaged[offset] ^= 1 << rng.randrange(8)
            malformed = root / "damaged.a"
            malformed.write_bytes(damaged)
            inspect(malformed)
        success = inspect(archive)
        if success[2] == 0:
            raise RuntimeError("Archive test did not exercise allocation")
        for failure in range(1, success[2] + 1):
            if inspect(archive, fail_at=failure)[0]:
                raise RuntimeError(f"Allocation failure {failure} was not propagated")
        objects = [compile_object(f"long_provider_filename_{i}", f"long function_{i}(void) {{ return {i}; }}\n")
                   for i in range(20)]
        archive = root / "many.a"
        run("ar", "rcs", archive, *objects)
        many = inspect(archive, "absent")
        if many[:2] != (1, 0) or many[2] <= success[2]:
            raise RuntimeError("Large archive did not exercise member growth")
        for failure in range(1, many[2] + 1):
            if inspect(archive, "absent", fail_at=failure)[0]:
                raise RuntimeError(f"Large archive allocation failure {failure} was not propagated")
        print(f"PASS Linux ELF archive inspection and {success[2] + many[2]} allocation failures")


if __name__ == "__main__":
    main()
