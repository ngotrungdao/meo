#!/usr/bin/env python3
"""Verify native buffers, bounds checks, and allocation cleanup."""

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
    data = json.loads((FIXTURES / "native_buffer_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="native-buffer-tests-") as directory:
        root = Path(directory)
        source, output, exe = root / "program.vo4", root / "program.c", root / "program.exe"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, probe = root / "api.o", root / "api.a", root / "allocation.exe"

        def require(command, message):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{message}: {text}")
            return text

        def cc_command(arguments):
            require([cc, *arguments], "C compiler buffer fixture failed")

        source.write_text(data["program"], encoding="utf-8")
        header.write_text(data["header"], encoding="utf-8")
        provider.write_text(data["provider"], encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            cc_command(["-c", "-o", obj, provider])
            require([ar, "rcs", archive, obj], "Buffer fixture archive failed")
        require([compiler, "--c-header", header, "--native-lib", archive, source],
                "Buffer executable failed to build")
        text = require([exe], "Buffer executable failed")
        if text != data["expected"]:
            raise RuntimeError(f"Buffer executable returned unexpected output: {text}")
        require([compiler, "--emit-c", "--c-header", header, source, output], "Buffer C emission failed")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                     include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
        else:
            cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                         FIXTURES / "allocation_probe.c", archive])
        text = require([probe], "Buffer allocation probe failed")
        if text != data["expected"]:
            raise RuntimeError(f"Buffer allocation probe failed: {text}")
        for failure in range(1, 33):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == data["expected"]:
                break
            if status != 1 or not re.search(
                r"^VO4 (object allocation|native buffer allocation|exception storage) failed$", text, re.MULTILINE
            ):
                raise RuntimeError(f"Buffer allocation failure {failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Buffer allocation failure sweep exceeded its limit")

        source.write_text("int64 const() { return 5; } void main() { print(const()); }", encoding="utf-8")
        require([compiler, source], "Contextual const identifier failed to compile")
        text = require([exe], "Contextual const identifier failed")
        if text != "5":
            raise RuntimeError(f"Contextual const identifier changed behavior: {text}")

        for case in data["cases"]:
            source.write_text(case["Source"], encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected buffer rejection '{case['Error']}': {text}")

        for index, fault in enumerate(data["faults"], 1):
            source.write_text(f"void main() {{ {fault['Code']} }}", encoding="utf-8")
            require([compiler, "--emit-c", source, output], "Buffer fault fixture failed to compile")
            fault_probe = root / f"fault-{index}.exe"
            if os.name == "nt":
                build_windows_executable(compiler, fault_probe, [FIXTURES / "allocation_probe.c"], root,
                                         include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                cc_command(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", fault_probe,
                             FIXTURES / "allocation_probe.c"])
            status, text = run_command([fault_probe], root)
            if status != 1 or fault["Error"] not in text:
                raise RuntimeError(f"Expected buffer runtime failure '{fault['Error']}': {text}")
        source.write_text(
            "int64 sideEffect() { print(99); return 1; } void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[1] = sideEffect(); }",
            encoding="utf-8"
        )
        require([compiler, source], "Buffer evaluation fixture failed to compile")
        status, text = run_command([exe], root)
        if status != 1 or "99" in text or "index out of bounds" not in text:
            raise RuntimeError(f"Buffer bounds check did not precede the value expression: {text}")
        for qualifier, header_qualifier, message in (
            ("", "const ", "Const buffer header mismatch was not rejected"),
            ("const ", "", "Mutable header for const buffer was not rejected"),
        ):
            source.write_text(
                f'extern "C" int64 native_fill({qualifier}nativebuffer v_data, int64 v_length); '
                "void main() { NativeBuffer s_buffer = new NativeBuffer(1); unsafe { native_fill(s_buffer, 1); } }",
                encoding="utf-8"
            )
            header.write_text(f"#include <stdint.h>\nint64_t native_fill({header_qualifier}void *, int64_t);\n",
                              encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "C header signature validation failed" not in text:
                raise RuntimeError(f"{message}: {text}")
        print(f"PASS native buffers (including {failure - 1} allocation failures)")


if __name__ == "__main__":
    main()
