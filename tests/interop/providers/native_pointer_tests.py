#!/usr/bin/env python3
"""Verify native pointers, C strings, and their failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


FIXTURES = TESTS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    data = json.loads((FIXTURES / "interop/providers/native_pointer_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="native-pointer-tests-") as directory:
        root = Path(directory)
        suffix = ".exe" if os.name == "nt" else ""
        source, output, exe = root / "program.meo", root / "program.c", root / ("program" + suffix)
        header, provider = root / "api.h", root / "api.c"
        obj, archive = root / "api.o", root / "api.a"
        shared = root / ("api.dll" if os.name == "nt" else
                         "api.dylib" if sys.platform == "darwin" else "api.so")
        probe, nul_probe = root / ("allocation" + suffix), root / ("nul-probe" + suffix)

        def require_cc(arguments):
            status, text = run_command([cc, *arguments], root)
            if status:
                raise RuntimeError(f"C compiler pointer fixture failed: {text}")

        source.write_text(data["program"], encoding="utf-8")
        header.write_text(data["header"], encoding="utf-8")
        provider.write_text(data["provider"], encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
            require_cc(["-DMEO_TEST_DLL", "-shared", "-o", shared, provider])
            libraries = (archive, shared)
            probe_library = archive
        elif sys.platform == "darwin":
            require_cc(["-dynamiclib", "-install_name", shared.resolve(), "-o", shared, provider])
            libraries = (shared,)
            probe_library = shared
        else:
            require_cc(["-c", "-o", obj, provider])
            status, text = run_command([find_archiver(cc), "rcs", archive, obj], root)
            if status:
                raise RuntimeError(f"Native pointer archive failed: {text}")
            require_cc(["-shared", "-o", shared, provider])
            libraries = (archive, shared)
            probe_library = archive
        for library in libraries:
            status, text = run_command([compiler, "--c-header", header, "--native-lib", library, source], root)
            if status:
                raise RuntimeError(f"Pointer executable failed to build: {text}")
            env = None
            if sys.platform.startswith("linux") and library == shared:
                env = os.environ.copy()
                env["LD_LIBRARY_PATH"] = os.pathsep.join(
                    filter(None, (str(root), env.get("LD_LIBRARY_PATH"))))
            status, text = run_command([exe], root, env)
            if status or text != data["expected"]:
                raise RuntimeError(f"Pointer executable returned unexpected output: {text}")

        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status:
            raise RuntimeError(f"Pointer C emission failed: {text}")
        if os.name == "nt":
            build_windows_executable(compiler, probe, [FIXTURES / "memory/allocations/providers/allocation_probe.c", probe_library], root,
                                     include_dirs=[root], extra_flags=["-DMEO_RUNTIME_VALIDATE"])
        else:
            require_cc(["-DMEO_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                         FIXTURES / "memory/allocations/providers/allocation_probe.c", probe_library])
        status, text = run_command([probe], root)
        if status or text != data["expected"]:
            raise RuntimeError(f"Pointer allocation probe failed: {text}")
        for failure in range(1, 33):
            status, text = run_command([probe, failure], root)
            if status == 0 and text == data["expected"]:
                break
            if status != 1 or not re.search(
                    r"^MEO (object allocation|string allocation|native buffer allocation|exception storage) failed$",
                    text, re.MULTILINE):
                raise RuntimeError(f"Pointer allocation failure {failure} was not cleaned up: {text}")
        else:
            raise RuntimeError("Pointer allocation failure sweep exceeded its limit")

        if os.name == "nt":
            build_windows_executable(compiler, nul_probe, [FIXTURES / "interop/providers/native/native_cstring_probe.c", probe_library], root,
                                     include_dirs=[root])
        else:
            require_cc(["-I", root, "-o", nul_probe, FIXTURES / "interop/providers/native/native_cstring_probe.c", probe_library])
        status, text = run_command([nul_probe], root)
        if status != 1 or text != "MEO C string contains NUL":
            raise RuntimeError(f"Embedded NUL was not rejected with cleanup: {text}")
        for case in data["cases"]:
            source.write_text(case["Source"], encoding="utf-8")
            output.write_text("preserved", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text or output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError(f"Expected pointer rejection '{case['Error']}': {text}")

        for program, header_text, message in (
            ('extern "C" int64 native_bytes(cstring textValue2); void main() { unsafe { native_bytes("x"); } }',
             "#include <stdint.h>\nint64_t native_bytes(char *);", "Mutable C-string header was not rejected"),
            ('extern "C" int64 native_check(NativePtr pointerValue); void main() { unsafe { native_check(null); } }',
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
