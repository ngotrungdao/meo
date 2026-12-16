#!/usr/bin/env python3
"""Verify native resource ownership, cleanup, and rejection diagnostics."""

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
    data = json.loads((FIXTURES / "native_resource_cases.json").read_text(encoding="utf-8"))
    declarations = data["declarations"]
    with tempfile.TemporaryDirectory(prefix="native-resource-tests-") as directory:
        root = Path(directory)
        source, output = root / "program.vo4", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, marker = root / "api.o", root / "api.a", root / "calls"

        def require_cc(arguments):
            status, text = run_command([cc, *arguments], root)
            if status:
                raise RuntimeError(f"C compiler resource fixture failed: {text}")

        def build(program, name, message):
            source.write_text(program, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status:
                raise RuntimeError(f"{message}: {text}")
            probe = root / name
            if os.name == "nt":
                build_windows_executable(compiler, probe, [FIXTURES / "allocation_probe.c", archive], root,
                                         include_dirs=[root], extra_flags=["-DVO4_RUNTIME_VALIDATE"])
            else:
                require_cc(["-DVO4_RUNTIME_VALIDATE", "-I", root, "-o", probe,
                             FIXTURES / "allocation_probe.c", archive])
            return probe

        def balanced():
            events = marker.read_text(encoding="utf-8") if marker.exists() else ""
            opened = 0
            for event in events:
                if event == "O":
                    opened += 1
                elif event == "C":
                    opened -= 1
                    if opened < 0:
                        raise RuntimeError(f"Duplicate native release: {events}")
                elif event not in ("U", "N"):
                    raise RuntimeError(f"Invalid native event: {events}")
            if opened:
                raise RuntimeError(f"Native resource leaked: {events}")
            if marker.exists():
                marker.unlink()
            return events

        header.write_text(data["header"], encoding="utf-8")
        provider.write_text(data["provider"], encoding="utf-8")
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        else:
            require_cc(["-c", "-o", obj, provider])
            status, text = run_command([ar, "rcs", archive, obj], root)
            if status:
                raise RuntimeError(f"Native resource archive failed: {text}")
        probe = build(data["program"], "probe.exe", "Resource fixture failed to compile")
        expected = "true\n42\nfalse\nfalse\n8\n7"
        status, text = run_command([probe], root)
        events = balanced()
        if status or text != expected or events != "OUCNOCOCOCOC":
            raise RuntimeError(f"Resource lifetime fixture failed ({events}): {text}")
        for failure in range(1, 65):
            status, text = run_command([probe, failure], root)
            events = balanced()
            if status == 0 and text == expected:
                break
            if status != 1 or not re.search(
                r"VO4 (object allocation|string allocation|native string allocation|exception storage|out of memory)", text
            ):
                raise RuntimeError(f"Resource failure {failure} did not clean up ({events}): {text}")
        else:
            raise RuntimeError("Resource allocation failure sweep exceeded its limit")

        for program, name, message, error in (
            (declarations + ' void main() { unsafe { NativeResource s_resource = new NativeResource(native_open("x", 1), native_close); s_resource.close(); print(native_use(s_resource)); } }',
             "closed.exe", "Closed resource fixture failed to compile", "native resource is closed"),
            (declarations + ' void main() { unsafe { NativeResource s_resource = new NativeResource(native_open("x", 1), native_close); NativeBuffer s_buffer = new NativeBuffer(1); print(s_buffer[1]); } }',
             "fault.exe", "Resource runtime fault fixture failed to compile", "index out of bounds"),
        ):
            probe = build(program, name, message)
            status, text = run_command([probe], root)
            events = balanced()
            if status != 1 or error not in text or events != "OC":
                raise RuntimeError(f"Resource failure '{error}' was not cleaned up ({events}): {text}")

        for case in data["cases"]:
            source.write_text(case["Source"], encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"Expected resource rejection '{case['Error']}': {text}")
        source.write_text(data["program"], encoding="utf-8")
        header.write_text(data["header"].replace("int64_t native_use(void *);", "int64_t native_use(const void *);"),
                          encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        if status == 0 or "C header signature validation failed" not in text:
            raise RuntimeError(f"Resource header mismatch was not rejected: {text}")
        print(f"PASS native resources (including {failure - 1} allocation failures)")


if __name__ == "__main__":
    main()
