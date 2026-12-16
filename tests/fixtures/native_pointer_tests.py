#!/usr/bin/env python3
"""Verify native pointers, C strings, and their failure cleanup."""

import argparse
import json
import os
from pathlib import Path
import re
import tempfile

from test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = Path(__file__).resolve().parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None
    data = json.loads((FIXTURES / "native_pointer_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="native-pointer-tests-") as directory:
        root = Path(directory)
        source, output, exe = root / "program.vo4", root / "program.c", root / "program.exe"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, dll = root / "api.o", root / "api.a", root / "api.dll"
        probe, nul_probe = root / "allocation.exe", root / "nul-probe.exe"

        def require_cc(arguments):
            status, text = run_command([cc, *arguments], root)
            if status:
                raise RuntimeError(f"C compiler pointer fixture failed: {text}")

        source.write_text(data["program"], encoding="utf-8")
        header.write_text(data["header"], encoding="utf-8")
        provider.write_text(data["provider"], encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            require_cc(["-c", "-o", obj, provider])
            status, text = run_command([ar, "rcs", archive, obj], root)
            if status:
                raise RuntimeError(f"Native pointer archive failed: {text}")
        require_cc(["-DVO4_TEST_DLL", "-shared", "-o", dll, provider])
        for library in (archive, dll):
            status, text = run_command([compiler, "--c-header", header, "--native-lib", library, source], root)
            if status:
                raise RuntimeError(f"Pointer executable failed to build: {text}")
            status, text = run_command([exe], root)
            if status or text != data["expected"]:
                raise RuntimeError(f"Pointer executable returned unexpected output: {text}")

        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status:
            raise RuntimeError(f"Pointer C emission failed: {text}")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            require_cc(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                         FIXTURES / "allocation_probe.c", archive])
        status, text = run_command([probe], root)
        if status or text != data["expected"]:
            raise RuntimeError(f"Pointer allocation probe failed: {text}")
        for failure in range(1, 33):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == data["expected"]:
                break
            if status != 1 or not re.search(r"^VO4 (string allocation|exception storage) failed$", text, re.MULTILINE):
                raise RuntimeError(f"Pointer allocation failure {failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Pointer allocation failure sweep exceeded its limit")

        if os.name == "nt":
            build_windows_executable(compiler, nul_probe, [FIXTURES / "native_cstring_probe.c", archive], root,
                                     include_dirs=[root])
        else:
            require_cc(["-I", root, "-o", nul_probe, FIXTURES / "native_cstring_probe.c", archive])
        status, text = run_command([nul_probe], root)
        if status != 1 or text != "VO4 C string contains NUL":
            raise RuntimeError(f"Embedded NUL was not rejected with cleanup: {text}")
        for case in data["cases"]:
            source.write_text(case["Source"], encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected pointer rejection '{case['Error']}': {text}")

        for program, header_text, message in (
            ('extern "C" int64 native_bytes(cstring v_text); void main() { unsafe { native_bytes("x"); } }',
             "#include <stdint.h>\nint64_t native_bytes(char *);", "Mutable C-string header was not rejected"),
            ('extern "C" int64 native_check(NativePtr v_pointer); void main() { unsafe { native_check(null); } }',
             "#include <stdint.h>\nint64_t native_check(int64_t);", "Native pointer header mismatch was not rejected"),
        ):
            source.write_text(program, encoding="utf-8")
            header.write_text(header_text, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"{message}: {text}")
        print(f"PASS native pointers and C strings (including {failure - 1} allocation failures)")


if __name__ == "__main__":
    main()
