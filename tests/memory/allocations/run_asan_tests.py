#!/usr/bin/env python3
"""Run Meo ownership regression cases with Windows MSVC AddressSanitizer."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import shutil
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"
WEAK_LIFETIME = ROOT / "tests" / "runtime" / "weak_lifetime"
COMPILER = ROOT / "dist" / "meo.exe"

CASES = (
    ("weak_lifetime", WEAK_LIFETIME, "10\n10\nnull\ntrue\n99\n10"),
    ("weak_reference_accounting", WEAK_LIFETIME, "\n".join(["true"] * 4)),
    ("embedded_lifetime", FIXTURES, "true\n7\ntrue\n12\ntrue\ntrue\ntrue"),
    ("embedded_list", FIXTURES, "41\ntrue\n42\ntrue\ntrue\ntrue"),
    ("memory_lifetime_randomized", FIXTURES, "1\ntrue\n17\ntrue\n103\ntrue\n20261210\ntrue\n2147483646\ntrue"),
    ("weak_cleanup", WEAK_LIFETIME, "true\ntrue\n2\ntrue\n3\n0"),
    ("weak_maps", FIXTURES, "\n".join(["true"] * 11)),
    ("embedded_maps", FIXTURES, "\n".join(["true"] * 8)),
    ("exception_cleanup", FIXTURES, "9\ntrue"),
    ("exception_finally", FIXTURES, "normal body\nnormal finally\nreturn body\nreturn finally\n4\nexception finally"),
    ("managed_nested_collection_replacement", FIXTURES, "\n".join(["true"] * 4)),
    ("switch_basic", FIXTURES, "true\nsubject evaluated once\ntrue\ngreen\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue\ntrue"),
)


def captured(command, cwd):
    return subprocess.run(command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                          encoding="utf-8", errors="replace")


def developer_command(developer, command, cwd):
    line = f'cmd.exe /d /c call "{developer}" -arch=x64 -host_arch=x64 >nul && {command}'
    return captured(line, cwd)


def build_sanitized(developer, source, executable, cwd):
    command = (f'cl /nologo /std:c11 /fsanitize=address /Zi /Od /MD '
               f'/DASAN_RUN /DMEO_RUNTIME_VALIDATE /Fe:"{executable}" "{source}"')
    result = developer_command(developer, command, cwd)
    if result.returncode:
        raise RuntimeError(f"AddressSanitizer build failed for {source} ({result.returncode}): {result.stdout}")


def invoke_sanitized(developer, executable, cwd, argument=None):
    command = f'"{executable}"'
    if argument:
        command += f" {argument}"
    return developer_command(developer, command, cwd)


def generate(compiler, source, destination, cwd):
    result = captured([str(compiler), "--emit-c", str(source), str(destination)], cwd)
    if result.returncode:
        raise RuntimeError(f"MEO C generation failed for {source}: {result.stdout}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=COMPILER)
    compiler = parser.parse_args().compiler.resolve()
    if os.name != "nt":
        raise RuntimeError("AddressSanitizer tests currently require Windows and MSVC")
    if not compiler.is_file():
        raise RuntimeError(f"MEO compiler not found: {compiler}. Build it first.")
    program_files = os.environ.get("ProgramFiles(x86)")
    vswhere = Path(program_files) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe" if program_files else None
    if not vswhere or not vswhere.is_file():
        raise RuntimeError("Visual Studio AddressSanitizer requires vswhere and the MSVC C++ x64 tools")
    result = captured([str(vswhere), "-latest", "-products", "*", "-requires",
                       "Microsoft.VisualStudio.Component.VC.Tools.x86.x64", "-property", "installationPath"], ROOT)
    if result.returncode or not result.stdout.strip():
        raise RuntimeError(f"Visual Studio MSVC C++ x64 tools were not found: {result.stdout}")
    developer = Path(result.stdout.strip()) / "Common7" / "Tools" / "VsDevCmd.bat"
    if not developer.is_file():
        raise RuntimeError(f"Visual Studio developer command script not found: {developer}")

    with tempfile.TemporaryDirectory(prefix="meo-asan-") as directory:
        scratch = Path(directory)
        self_test = scratch / "asan-self-test.c"
        self_test.write_text(
            "#include <stdlib.h>\nint main(void) {\n"
            "    volatile int *value = (volatile int *)malloc(sizeof(*value));\n"
            "    if (!value) return 2;\n"
            "    *value = 7;\n    free((void *)value);\n    return *value;\n}\n",
            encoding="ascii",
        )
        self_test_exe = scratch / "asan-self-test.exe"
        build_sanitized(developer, self_test, self_test_exe, scratch)
        result = invoke_sanitized(developer, self_test_exe, scratch)
        if result.returncode == 0 or "AddressSanitizer: heap-use-after-free" not in result.stdout:
            raise RuntimeError(f"AddressSanitizer did not detect the intentional use-after-free "
                               f"({result.returncode}): {result.stdout}")
        print("PASS AddressSanitizer detects intentional use-after-free")

        probe = scratch / "probe.c"
        generated = scratch / "program.c"
        shutil.copy2(FIXTURES / "memory/allocations/providers/allocation_probe.c", probe)
        for name, source_root, expected in CASES:
            executable = scratch / f"{name}.exe"
            generate(compiler, source_root / f"{name}.meo", generated, scratch)
            build_sanitized(developer, probe, executable, scratch)
            result = invoke_sanitized(developer, executable, scratch)
            if result.returncode or result.stdout.rstrip("\r\n") != expected:
                raise RuntimeError(f"AddressSanitizer test failed for {name} "
                                   f"({result.returncode}): {result.stdout}")
            print(f"PASS ASan {name}")

        generate(compiler, WEAK_LIFETIME / "weak_reference_accounting.meo", generated, scratch)
        accounting_source = scratch / "weak_reference_accounting_probe.c"
        accounting_exe = scratch / "weak-reference-accounting-probe.exe"
        shutil.copy2(WEAK_LIFETIME / "weak_reference_accounting_probe.c", accounting_source)
        build_sanitized(developer, accounting_source, accounting_exe, scratch)
        for mode in ("duplicate", "overcount"):
            result = invoke_sanitized(developer, accounting_exe, scratch, mode)
            if result.returncode == 0 or "MEO runtime invariant failed: weak reference count does not match live weak handles" not in result.stdout:
                raise RuntimeError(f"Weak-reference accounting self-test failed for {mode} "
                                   f"({result.returncode}): {result.stdout}")
            print(f"PASS weak-accounting checker detects {mode}")


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
