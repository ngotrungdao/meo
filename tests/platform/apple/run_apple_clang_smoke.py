#!/usr/bin/env python3
"""Compile and execute Meo-generated C with a native Clang backend.

Generate the input on a supported Meo host using --emit-c and
tests/platform/apple/providers/apple_ffi_smoke.h. A macOS run tests only the current host
architecture; running this script elsewhere does not establish Apple support.
"""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import platform
import subprocess
import tempfile


FIXTURES = TESTS


def run(command, cwd):
    result = subprocess.run([str(value) for value in command], cwd=cwd,
                            capture_output=True, text=True, encoding="utf-8",
                            errors="replace", timeout=120)
    if result.returncode:
        raise RuntimeError(f"{command}: exit {result.returncode}\n{result.stdout}{result.stderr}")
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--generated-c", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--reference-cc", type=Path,
                        help="Also test struct calls across this independent C compiler")
    args = parser.parse_args()
    generated, compiler = args.generated_c.resolve(), args.cc.resolve()
    if not generated.is_file() or not compiler.is_file():
        parser.error("generated C and compiler must be existing files")

    with tempfile.TemporaryDirectory(prefix="meo-apple-clang-smoke-") as directory:
        root = Path(directory)
        executable = root / ("probe.exe" if platform.system() == "Windows" else "probe")
        run([compiler, "-std=c99", "-I", FIXTURES, generated,
             FIXTURES / "platform/apple/providers/apple_ffi_smoke.c", "-o", executable], root)
        if platform.system() == "Darwin":
            image = executable.read_bytes()[:8]
            cpu = {"arm64": 0x0100000C, "x86_64": 0x01000007}.get(platform.machine().lower())
            if not cpu or image[:4] != b"\xcf\xfa\xed\xfe" or int.from_bytes(image[4:], "little") != cpu:
                raise RuntimeError(f"Expected a native 64-bit Mach-O executable, got {image.hex()}")
        output = run([executable], root)
        if output.strip() != "42":
            raise RuntimeError(f"Unexpected smoke test output: {output!r}")
        print(f"PASS generated C and native provider on {platform.system()} {platform.machine()}")
        pairs = [(compiler, compiler)]
        if args.reference_cc:
            reference = args.reference_cc.resolve()
            if not reference.is_file():
                parser.error("reference C compiler must be an existing file")
            pairs += [(compiler, reference), (reference, compiler), (reference, reference)]
        failures = []
        for index, (provider_cc, caller_cc) in enumerate(pairs):
            pair = f"{provider_cc.name} -> {caller_cc.name}"
            for kind, provider_source, caller_source in (
                ("scalar", FIXTURES / "platform/apple/providers/apple_ffi_smoke.c", generated),
                ("struct", FIXTURES / "platform/apple/providers/apple_abi_smoke_provider.c", FIXTURES / "platform/apple/providers/apple_abi_smoke_consumer.c"),
            ):
                provider = root / f"{kind}-provider-{index}.o"
                executable = root / (f"{kind}-{index}.exe" if platform.system() == "Windows" else f"{kind}-{index}")
                try:
                    run([provider_cc, "-std=c99", "-I", FIXTURES, "-c",
                         provider_source, "-o", provider], root)
                    print(f"{kind} provider object magic ({pair}): {provider.read_bytes()[:4].hex()}")
                    run([caller_cc, "-std=c99", "-I", FIXTURES,
                         caller_source, provider, "-o", executable], root)
                    output = run([executable], root)
                    if kind == "scalar" and output.strip() != "42":
                        raise RuntimeError(f"Unexpected scalar smoke test output: {output!r}")
                except RuntimeError as error:
                    failures.append(f"{kind} {pair}: {error}")
                    print(f"FAIL C {kind} probe: {pair}")
                else:
                    print(f"PASS C {kind} probe: {pair}")
            if platform.system() == "Darwin":
                for kind, provider_sources, caller_source in (
                    ("scalar", [FIXTURES / "platform/apple/providers/apple_ffi_smoke.c"], generated),
                    ("struct", [FIXTURES / "platform/apple/providers/apple_abi_smoke_provider.c",
                                FIXTURES / "platform/apple/providers/apple_abi_smoke_perturb.c"],
                     FIXTURES / "platform/apple/providers/apple_abi_smoke_consumer.c"),
                    ("bridge", [FIXTURES / "platform/apple/providers/apple_abi_smoke_provider.c",
                                FIXTURES / "platform/apple/providers/apple_abi_smoke_perturb.c",
                                FIXTURES / "platform/apple/providers/apple_abi_smoke_bridge.c"],
                     FIXTURES / "platform/apple/providers/apple_abi_smoke_bridge_consumer.c"),
                ):
                    library = root / f"lib{kind}-{index}.dylib"
                    executable = root / f"shared-{kind}-{index}"
                    try:
                        run([provider_cc, "-std=c99", "-shared", "-I", FIXTURES,
                             *provider_sources, "-o", library], root)
                        print(f"shared {kind} provider magic ({pair}): {library.read_bytes()[:4].hex()}")
                        run([caller_cc, "-std=c99", "-I", FIXTURES,
                             caller_source, library, "-o", executable], root)
                        output = run([executable], root)
                        if kind == "scalar" and output.strip() != "42":
                            raise RuntimeError(f"Unexpected shared scalar output: {output!r}")
                    except RuntimeError as error:
                        failures.append(f"shared {kind} {pair}: {error}")
                        print(f"FAIL shared {kind} probe: {pair}")
                    else:
                        print(f"PASS shared {kind} probe: {pair}")
        if failures:
            raise RuntimeError("C interoperability probes failed:\n" + "\n".join(failures))


if __name__ == "__main__":
    main()
