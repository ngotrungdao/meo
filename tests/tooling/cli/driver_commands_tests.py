#!/usr/bin/env python3
"""Verify the create/run developer commands without a shell or hidden build path."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


def debug_section_sizes(executable, cc):
    """Return .debug_info/.debug_line sizes when an objdump is available."""
    if sys.platform == "darwin":
        return None
    candidates = []
    if os.name == "nt":
        candidates.append(cc.parent / "llvm-objdump.exe")
    else:
        candidates += [cc.parent / "llvm-objdump", Path(shutil.which("llvm-objdump") or ""),
                       Path(shutil.which("objdump") or "")]
    for tool in candidates:
        if not tool or not tool.is_file():
            continue
        result = subprocess.run([str(tool), "-h", str(executable)], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True)
        if result.returncode:
            continue
        sizes = {}
        for line in result.stdout.splitlines():
            for section in (".debug_info", ".debug_line"):
                match = re.search(rf"{section}\s+([0-9a-fA-F]+)", line)
                if match:
                    sizes[section] = int(match.group(1), 16)
        if sizes.get(".debug_info"):
            return sizes
    return None


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    root = Path(tempfile.mkdtemp(prefix="meo-driver-commands-"))
    try:
        def run(arguments, cwd=root, expect=None):
            result = subprocess.run([str(compiler), *map(str, arguments)], cwd=cwd,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            status = result.returncode
            if os.name == "nt" and status >= 0x80000000:
                status -= 0x100000000
            stdout = result.stdout.decode("utf-8", errors="replace").replace("\r\n", "\n")
            stderr = result.stderr.decode("utf-8", errors="replace").replace("\r\n", "\n")
            if expect is not None and (status != expect[0] or stdout != expect[1] or stderr != expect[2]):
                raise RuntimeError(f"command {arguments!r} returned {(status, stdout, stderr)!r}; expected {expect!r}")
            return status, stdout, stderr

        def require_output(arguments, cwd, expected_status, contains, label):
            status, stdout, stderr = run(arguments, cwd)
            if status != expected_status or contains not in stdout + stderr:
                raise RuntimeError(f"{label} failed: {(status, stdout, stderr)!r}")

        status, stdout, _ = run(["help"])
        if status or "meo create cli <name>" not in stdout or "meo run [--]" not in stdout:
            raise RuntimeError("top-level help did not describe the developer commands")

        status, stdout, stderr = run(["create", "cli", "cli_app"])
        if status or stdout != "Created cli_app\nNext: cd cli_app && meo run\n" or stderr:
            raise RuntimeError(f"create cli failed: {(status, stdout, stderr)!r}")
        project = root / "cli_app"
        expected = {
            "meo.toml": '[package]\nname = "cli_app"\nkind = "application"\n',
            ".gitignore": "build/\n.meo/\n",
        }
        for relative, content in expected.items():
            if (project / relative).read_text(encoding="utf-8") != content:
                raise RuntimeError(f"created {relative} has unexpected content")
        if not (project / "README.md").is_file() or not (project / "src" / "cli_app" / "main.meo").is_file():
            raise RuntimeError("create cli did not create the documented files")
        for arguments in (["create", "--help"], ["create", "cli", "--help"]):
            status, stdout, stderr = run(arguments)
            if status or stderr or "usage: meo create cli" not in stdout:
                raise RuntimeError(f"create help failed: {arguments}")
        status, _, stderr = run(["create", "cli", "café"])
        if status or stderr or not (root / "café" / "src" / "café" / "main.meo").is_file():
            raise RuntimeError("create cli did not support a Unicode module name")

        sentinel = project / "README.md"
        before = sentinel.read_bytes()
        status, _, _ = run(["create", "cli", "cli_app"])
        if not status or sentinel.read_bytes() != before:
            raise RuntimeError("create cli overwrote an existing project")
        for arguments in (["create"], ["create", "unknown", "x"], ["create", "cli", "bad-name"],
                          ["create", "cli", "--help", "x"]):
            status, _, _ = run(arguments)
            if status != 2:
                raise RuntimeError(f"invalid create arguments were not rejected: {arguments}")

        run(["run"], cwd=project, expect=(0, "Hello, world!\n", ""))
        run(["run", "--"], cwd=project, expect=(0, "Hello, world!\n", ""))
        run(["run", "--", "Ada"], cwd=project, expect=(0, "Hello, Ada!\n", ""))
        run(["run", "--", "two words"], cwd=project, expect=(0, "Hello, two words!\n", ""))
        run(["run", "--", ""], cwd=project, expect=(0, "Hello, !\n", ""))
        run(["run", "--", "Bình"], cwd=project, expect=(0, "Hello, Bình!\n", ""))
        run(["run"], cwd=project / "src" / "cli_app", expect=(0, "Hello, world!\n", ""))
        status, stdout, stderr = run(["run", "--help"], cwd=project)
        if status or stderr or "usage: meo run" not in stdout:
            raise RuntimeError("run --help failed")
        for arguments in (["run", "extra"], ["run", "--unknown"]):
            status, _, _ = run(arguments, cwd=project)
            if status != 2:
                raise RuntimeError(f"invalid run arguments were not rejected: {arguments}")
        status, stdout, stderr = run(["run"], cwd=root)
        if status != 1 or stdout or "cannot find meo.toml" not in stderr:
            raise RuntimeError("run outside a project did not fail clearly")

        executable_name = "cli_app.exe" if os.name == "nt" else "cli_app"
        normal = project / "build" / executable_name
        debug = project / "build" / "debug" / executable_name
        status, stdout, stderr = run(["build"], cwd=project)
        if status or stderr or Path(stdout.strip()).resolve() != normal.resolve():
            raise RuntimeError(f"normal package build changed: {(status, stdout, stderr)!r}")
        normal_hash = hashlib.sha256(normal.read_bytes()).hexdigest()
        status, stdout, stderr = run(["build", "--debug"], cwd=project)
        if status or stderr or Path(stdout.strip()).resolve() != debug.resolve() or not debug.is_file():
            raise RuntimeError(f"debug package build failed: {(status, stdout, stderr)!r}")
        if hashlib.sha256(normal.read_bytes()).hexdigest() != normal_hash:
            raise RuntimeError("debug build changed the normal artifact")
        normal_profile = debug_section_sizes(normal, args.cc)
        debug_profile = debug_section_sizes(debug, args.cc)
        if not debug_profile and (sys.platform.startswith("linux") or os.name == "nt"):
            raise RuntimeError("no objdump available to verify debug sections")
        if normal_profile and debug_profile:
            if debug_profile.get(".debug_info", 0) <= normal_profile.get(".debug_info", 0) or \
                    debug_profile.get(".debug_line", 0) <= normal_profile.get(".debug_line", 0):
                raise RuntimeError("debug artifact did not contain expanded DWARF sections")

        debug_run = subprocess.run([str(debug), "Debug"], cwd=project,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if debug_run.returncode or debug_run.stderr or \
                debug_run.stdout.decode("utf-8", "replace").replace("\r\n", "\n") != "Hello, Debug!\n":
            raise RuntimeError(f"debug artifact behavior changed: {debug_run}")
        debug_hash = hashlib.sha256(debug.read_bytes()).hexdigest()

        source = project / "src" / "cli_app" / "main.meo"
        source.write_text(
            "module cli_app;\n"
            "import std.console { print };\n"
            "import std.process as process;\n"
            "void main() {\n"
            "    try {\n"
            "        int64 countValue = process.argumentCount();\n"
            "        print(`count:${countValue}`);\n"
            "        int64 indexValue = 0;\n"
            "        while (indexValue < countValue) {\n"
            "            if (process.argumentCount() != countValue || process.argumentAt(indexValue) != process.argumentAt(indexValue)) { process.setExitCode(2); return; }\n"
            "            print(`arg:${process.argumentAt(indexValue)}`);\n"
            "            indexValue = indexValue + 1;\n"
            "        }\n"
            "        process.setExitCode(7);\n"
            "    } catch (process.ProcessError errorValue) {\n"
            "        process.setExitCode(1);\n"
            "    }\n"
            "}\n", encoding="utf-8")
        values = ["alpha", "", "two words", "Bình", 'a"b', "tail with space\\", "😀", "*", "?"]
        run(["run", "--", *values], cwd=project,
            expect=(7, f"count:{len(values)}\n" + "".join(f"arg:{v}\n" for v in values), ""))
        run(["run"], cwd=project, expect=(7, "count:0\n", ""))
        source.write_text("module cli_app; void main() { invalid }\n", encoding="utf-8")
        status, stdout, stderr = run(["run"], cwd=project)
        if status == 0 or stdout or not stderr:
            raise RuntimeError("run executed or hid a failed build")
        status, stdout, stderr = run(["build", "--debug"], cwd=project)
        if status == 0 or stdout or not stderr:
            raise RuntimeError("failed debug build was not reported")
        if hashlib.sha256(debug.read_bytes()).hexdigest() != debug_hash:
            raise RuntimeError("failed debug build replaced the previous debug executable")

        # Source packages are dependencies, not standalone shared-library artifacts.
        run(["create", "cli", "consumer"], expect=(0, "Created consumer\nNext: cd consumer && meo run\n", ""))
        consumer = root / "consumer"
        parent_before = (consumer / "meo.toml").read_bytes()
        status, _, stderr = run(["create", "package", "helpers"], cwd=consumer)
        if status or stderr:
            raise RuntimeError(f"create package failed: {stderr}")
        package = consumer / "helpers"
        manifest = package / "meo.toml"
        original = manifest.read_text(encoding="utf-8")
        if 'kind = "package"' not in original or (consumer / "meo.toml").read_bytes() != parent_before:
            raise RuntimeError("source package kind or unchanged parent manifest contract failed")
        for arguments in (["create", "package", "--help"], ["help", "create"]):
            status, stdout, stderr = run(arguments)
            if status or stderr or "meo create package <name>" not in stdout:
                raise RuntimeError("package help is missing")
        status, _, _ = run(["create", "package", "helpers"], cwd=consumer)
        if not status or manifest.read_text(encoding="utf-8") != original:
            raise RuntimeError("create package overwrote an existing destination")
        for bad in ("bad-name", "../escape"):
            if run(["create", "package", bad], cwd=consumer)[0] != 2:
                raise RuntimeError("invalid package name was accepted")
        require_output(["build"], package, 1, "has no standalone artifact", "source package standalone build")
        if list((package / "build").glob("*.dll")) or list((package / "build").glob("*.so")):
            raise RuntimeError("source package produced a shared library")
        manifest.write_text(original + 'artifact = "native"\n', encoding="utf-8")
        require_output(["check"], package, 1, "cannot select a standalone artifact", "source package artifact rejection")
        manifest.write_text(original + 'entry = "src/helpers/main.meo"\n', encoding="utf-8")
        require_output(["check"], package, 1, "package.entry", "source package entry rejection")
        manifest.write_text(original, encoding="utf-8")
        run(["check"], cwd=package, expect=(0, "", ""))
        status, _, stderr = run(["test"], cwd=package / "example")
        if status or stderr:
            raise RuntimeError(f"source package example tests failed: {stderr}")
        (consumer / "meo.toml").write_text(parent_before.decode() + '\n[dependencies]\nhelpers = { path = "helpers" }\n', encoding="utf-8")
        (consumer / "src/consumer/main.meo").write_text(
            "module consumer;\nimport helpers { doubleValue };\nimport std.console { print };\n"
            "void main() { print(doubleValue(21)); }\n", encoding="utf-8")
        run(["run"], cwd=consumer, expect=(0, "42\n", ""))
        status, _, stderr = run(["build", "--debug"], cwd=consumer)
        if status or stderr:
            raise RuntimeError(f"source package debug consumer failed: {stderr}")
        # Existing native-library creation and output remain available.
        status, _, stderr = run(["create", "lib", "native_lib"])
        if status or stderr or 'kind = "library"' not in (root / "native_lib/meo.toml").read_text():
            raise RuntimeError("create lib no longer creates a native library")
        status, _, stderr = run(["build"], cwd=root / "native_lib")
        if status or stderr:
            raise RuntimeError(f"native library build failed: {stderr}")
        suffix = ".dll" if os.name == "nt" else ".dylib" if sys.platform == "darwin" else ".so"
        if not list((root / "native_lib/build").rglob("*" + suffix)):
            raise RuntimeError("create lib did not produce a native shared library")

        library = root / "lib_app"
        (library / "src" / "lib_app").mkdir(parents=True)
        (library / "meo.toml").write_text('[package]\nname = "lib_app"\nkind = "library"\n', encoding="utf-8")
        (library / "src" / "lib_app" / "main.meo").write_text("module lib_app;\n", encoding="utf-8")
        status, stdout, stderr = run(["run"], cwd=library)
        if status == 0 or stdout or "requires an application package" not in stderr:
            raise RuntimeError("run accepted a library package")
        status, stdout, stderr = run(["build", "--debug"], cwd=library)
        if status == 0 or stdout or "debug profile requires an application package" not in stderr:
            raise RuntimeError("debug profile accepted a library package")
        print("PASS driver create/run commands", flush=True)
    finally:
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    main()
