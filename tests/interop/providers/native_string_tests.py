#!/usr/bin/env python3
"""Verify owned native strings, UTF-8 validation, and resource cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import shutil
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
    mac = sys.platform == "darwin"
    data = json.loads((FIXTURES / "interop/providers/native_string_cases.json").read_text(encoding="utf-8"))
    with tempfile.TemporaryDirectory(prefix="native-string-tests-") as directory:
        root = Path(directory)
        app = root / "app"
        app.mkdir()
        source, output = app / "main.meo", root / "program.c"
        header, provider = root / "api.h", root / "api.c"
        obj, archive, marker = root / "api.o", root / ("api.dylib" if mac else "api.a"), root / "native_string_events"
        suffix = ".exe" if os.name == "nt" else ""
        probe_index = 0

        def require(command, cwd=root):
            status, text = run_command(command, cwd)
            if status:
                raise RuntimeError(f"Native string command failed: {text}")

        def balanced():
            events = marker.read_text(encoding="utf-8") if marker.exists() else ""
            live = 0
            for event in events:
                if event == "O":
                    live += 1
                elif event == "C":
                    live -= 1
                    if live < 0:
                        raise RuntimeError(f"Double release: {events}")
                else:
                    raise RuntimeError(f"Unexpected native event: {events}")
            if live:
                raise RuntimeError(f"Native string resource leaked: {events}")
            if marker.exists():
                marker.unlink()
            return events

        def build(program):
            nonlocal probe_index
            probe = root / f"probe-{probe_index}.exe"
            probe_index += 1
            source.write_text(program, encoding="utf-8")
            require([compiler, "--emit-c", "--c-header", header, source, output])
            flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_EXAMPLE_NATIVE_PROBE"]
            unit = FIXTURES / "memory/allocations/providers/allocation_probe.c"
            if os.name == "nt":
                build_windows_executable(compiler, probe, [unit], root, [root], flags)
            else:
                require([cc, *flags, "-I", root, "-o", probe, unit])
            return probe

        shutil.copyfile(FIXTURES / "interop/providers/native/native_string_fixture.h", header)
        shutil.copyfile(FIXTURES / "interop/providers/native/native_string_fixture.c", provider)
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, archive, root)
        elif mac:
            require([cc, "-dynamiclib", provider, "-o", archive])
        else:
            require([cc, "-fPIC", "-c", "-o", obj, provider])
            require([find_archiver(cc), "rcs", archive, obj])
        user_native, user_builtin = root / "native", root / "builtin"
        user_native.mkdir()
        user_builtin.mkdir()
        (user_native / "main.meo").write_text(
            "module native; import std.native as built; public exception NativeStringError { int64 codeValue; } public int64 value() { return 42; }",
            encoding="utf-8"
        )
        (user_builtin / "main.meo").write_text(
            "module builtin; public int64 value() { return 1; }", encoding="utf-8"
        )
        probe = build(data["program"])
        status, text = run_command([probe], root)
        events = balanced()
        if status or text != data["expected"] or len(events) != 40:
            raise RuntimeError(f"Native string probe failed: {text}; events: {events}")
        require([compiler, "--c-header", header, "--native-lib", archive, source])
        status, text = run_command([app / ("main" + suffix)], root)
        events = balanced()
        if status or text != data["expected"] or len(events) != 40:
            raise RuntimeError(f"Native string executable failed: {text}; events: {events}")

        probe = build(data["success"])
        seen_null = seen_string = False
        for failure in range(1, 65):
            status, text = run_command([probe, failure], root)
            events = balanced()
            if status == 0 and text == "abc":
                break
            if status == 0 and text == "null":
                seen_null = True
            elif status == 1 and re.search(r"MEO (native buffer allocation|object allocation|string allocation) failed", text):
                seen_string |= "MEO string allocation failed" in text
            else:
                raise RuntimeError(f"Native string allocation failure {failure} leaked or failed incorrectly: {text}; {events}")
        else:
            raise RuntimeError("Native string success allocation sweep exceeded its limit")
        if not seen_null or not seen_string:
            raise RuntimeError("Native string success allocation sweep did not exercise the required failures")

        probe = build(data["errorProgram"])
        exception_failures = 0
        for failure in range(1, 65):
            status, text = run_command([probe, failure], root)
            events = balanced()
            if status == 0 and text == "utf8\ntrue":
                break
            if status == 0 and text == "null":
                continue
            if status != 1 or not re.search(r"MEO (native buffer allocation|object allocation|string allocation|exception storage) failed", text):
                raise RuntimeError(f"Native string exception allocation failure {failure} was not cleaned up: {text}; {events}")
            if "MEO exception storage failed" in text:
                exception_failures += 1
        else:
            raise RuntimeError("Native string exception allocation sweep exceeded its limit")
        if exception_failures < 2:
            raise RuntimeError("Native string exception allocation sweep missed exception-storage failures")
        for name, expected in (("noImport", "abc"), ("generic", "value:abc\nabc\n42")):
            probe = build(data[name])
            status, text = run_command([probe], root)
            events = balanced()
            if status or text != expected:
                raise RuntimeError(f"Native string {name} conversion failed: {text}; {events}")

        package = root / "package"
        package_app, package_native, package_lib = package / "src" / "app", package / "src" / "native", package / "native"
        for path in (package_app, package_native, package_lib):
            path.mkdir(parents=True)
        (package / "meo.toml").write_text(
            f"[package]\nname = 'app'\nkind = 'application'\n[native]\nheaders = ['native/api.h']\nlibraries = ['native/{archive.name}']\n",
            encoding="utf-8"
        )
        shutil.copyfile(header, package_lib / "api.h")
        shutil.copyfile(archive, package_lib / archive.name)
        shutil.copyfile(user_native / "main.meo", package_native / "main.meo")
        (package_app / "main.meo").write_text("""\
module app; import std.console { print }; import std.native { NativeStringError }; import native as user;
extern "C" NativePtr native_get(int64 modeValue);
extern "C" void native_release(NativePtr pointerValue);
void main() {
    print(user.value());
    unsafe {
        own NativeResource textOwner = new NativeResource(native_get(1), native_release);
        try { print(textOwner.copyUtf8Z(4)); }
        catch (NativeStringError errorValue) { print(errorValue.reasonValue); }
    }
}
""", encoding="utf-8")
        require([compiler, "build"], package)
        status, text = run_command([package / "build" / ("app" + suffix)], root)
        events = balanced()
        if status or text != "42\nabc":
            raise RuntimeError(f"Native string package failed: {text}; {events}")
        for case in data["cases"]:
            bad = ("module app; import std.native as nt;" + data["declarations"] +
                   "void main() { unsafe { own NativeResource textOwner = new NativeResource(native_get(1), native_release); " +
                   case["Call"] + "; } }")
            source.write_text(bad, encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or case["Error"] not in text:
                raise RuntimeError(f"Native string invalid call was not rejected ({case['Error']}): {text}")
        print("PASS owned native strings, guarded bounds, UTF-8, and cleanup")


if __name__ == "__main__":
    main()
