#!/usr/bin/env python3
"""Build and exercise examples, including allocation-failure cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import errno
import json
import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive, build_windows_executable, find_archiver, run_command


ROOT = TESTS.parent
FIXTURES = TESTS
ALLOCATION_FAILURE = re.compile(
    r"MEO (object allocation|string allocation|native buffer allocation|exception storage|"
    r"weak handle acquisition|embedded object allocation|embedded list allocation|"
    r"map allocation|set allocation) failed"
)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    suffix = ".exe" if os.name == "nt" else ""
    ar = find_archiver(cc) if os.name != "nt" else None
    cases = json.loads((FIXTURES / "tooling/cli/example_cases.json").read_text(encoding="utf-8-sig"))
    env = os.environ.copy()
    env.pop("MEO_FS_FAULT", None)
    with tempfile.TemporaryDirectory(prefix="meo-example-tests-") as directory:
        root = Path(directory)
        for item in cases["files"]:
            relative = Path(*PureWindowsPath(item).parts)
            target = root / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(ROOT / "examples" / relative, target)

        def require(command, cwd=root, expected=None, child_env=env):
            status, text = run_command(command, cwd, child_env)
            if status or (expected is not None and text != expected):
                raise RuntimeError(f"Example command {command} failed ({status}): {text}")
            return text

        def test_source(name, expected, sweep=False, module="", reset="", native=False,
                        archive=None, handled=()):
            folder = root / name
            cwd = folder if module and name != "63_owned_native_string" else root
            source_folder = folder / module if module else folder
            source = source_folder / "main.meo"
            program = source_folder / ("main" + suffix)
            generated = folder / "program.c"
            probe = folder / "allocation.exe"
            native_args = ["--c-header", folder / "api.h", "--native-lib", archive] if archive else []
            reset_path = folder / reset if reset else None

            def reset_output():
                if reset_path and reset_path.exists():
                    reset_path.unlink()

            require([compiler, *native_args, source], cwd)
            reset_output()
            require([program], cwd, expected)
            require([compiler, "--emit-c", *native_args, source, generated], cwd)
            probe_source = "allocation_probe.c"
            if module and not native:
                probe_source = "filesystem_probe.c" if os.name == "nt" else "linux_filesystem_probe.c"
            command = [cc, "-DMEO_RUNTIME_VALIDATE", "-I", folder, "-o", probe, input_path(probe_source)]
            if native:
                command.append("-DMEO_EXAMPLE_NATIVE_PROBE")
            elif archive:
                command.append(archive)
            if os.name == "nt":
                sources = [input_path(probe_source)]
                if not native and archive:
                    sources.append(archive)
                flags = ["-DMEO_RUNTIME_VALIDATE"]
                if native:
                    flags.append("-DMEO_EXAMPLE_NATIVE_PROBE")
                build_windows_executable(compiler, probe, sources, cwd, include_dirs=[folder],
                                         extra_flags=flags)
            else:
                require([*command, "-lm"], cwd)
            reset_output()
            require([probe], cwd, expected)
            if native or sweep:
                seen = set()
                for failure in range(1, 129):
                    reset_output()
                    status, text = run_command([probe, failure], cwd, env)
                    if status == 0 and text == expected:
                        break
                    if status == 0 and text in handled:
                        seen.add(text)
                        continue
                    if status != 1 or not ALLOCATION_FAILURE.search(text):
                        raise RuntimeError(f"Example allocation failure {failure} was not cleaned up ({name}): {text}")
                else:
                    raise RuntimeError(f"Example allocation failure sweep exceeded its limit ({name})")
                if seen != set(handled):
                    raise RuntimeError(f"Example native allocation failures not exercised ({name}): {set(handled) - seen}")
                print(f"PASS {name} ({failure - 1} allocation failures)", flush=True)

        for case in cases["cases"]:
            test_source(**case)
            name = case["name"]
            if name in ("85_filesystem_write_text", "87_filesystem_save_text"):
                filename = "meo-write-text-example.txt" if name.startswith("85") else "meo-save-text-example.txt"
                if (root / name / filename).read_text(encoding="utf-8") != case["expected"]:
                    raise RuntimeError(f"Example {name} produced incorrect file contents")
            if name == "86_binary_files":
                folder = root / name
                binary = folder / "meo-binary-example.bin"
                if binary.read_bytes() != bytes((0, 255, 65, 128)):
                    raise RuntimeError("Binary example produced incorrect file contents")
                probe = folder / "allocation.exe"
                for fault, expected in (
                    ("short-write", "3\nShort write" if os.name == "nt" else "1\nShort write"),
                    ("zero-write", "0\nShort write"),
                    ("short-read", "4\n1\n0\nShort read"),
                ):
                    if binary.exists():
                        binary.unlink()
                    fault_env = env.copy()
                    fault_env["MEO_FS_FAULT"] = fault
                    require([probe], folder, expected, fault_env)
                binary.write_bytes(b"\x07")
                require([probe], folder, f"open\n{80 if os.name == 'nt' else errno.EEXIST}")
                if binary.read_bytes() != b"\x07":
                    raise RuntimeError("Binary example did not protect an existing file")

        folder = root / "65_filesystem_create"
        require([compiler, folder / "create" / "main.meo"])
        require([folder / "create" / ("main" + suffix)], folder, "3\n1\n86")
        if (folder / "meo-new-example.bin").read_text(encoding="utf-8") != "V":
            raise RuntimeError("Filesystem creation example did not truncate the file")

        def make_archive(folder):
            if sys.platform == "darwin":
                library = folder / "api.dylib"
                require([cc, "-dynamiclib", "-o", library, folder / "api.c"])
                return library
            obj, archive = folder / "api.o", folder / "api.a"
            if os.name == "nt":
                build_windows_coff_archive(compiler, folder / "api.c", archive, folder)
            else:
                require([cc, "-c", "-o", obj, folder / "api.c"])
                require([ar, "rcs", archive, obj])
            return archive

        archive = make_archive(root / "54_native_interop")
        test_source("54_native_interop", "5\n6\ntrue\n9\n2\n42\n7\n0\nfalse\n0", archive=archive)
        native_examples = (
            ("56_sensor_report", "Readings:\n3\nSum:\n69\nhigh\n3\n0", ("Unable to open sensor\n0",)),
            ("57_native_utf8", "5\n662\n99\n169\n3\n298", ()),
            ("58_native_resource_lifetime", "false\n7\n1\n8\n2\n1\n0\n2",
             ("false\nUnable to open handle\n0\n0", "false\n7\n1\nUnable to open handle\n0\n1")),
            ("63_owned_native_string", "unterminated\n3\ntrue\nfalse\ntrue\n0", ("Native allocation failed",)),
        )
        for name, expected, handled in native_examples:
            archive = make_archive(root / name)
            module = "native_demo" if name == "63_owned_native_string" else ""
            test_source(name, expected, module=module, native=True, archive=archive, handled=handled)

        app = root / "53_local_packages" / "app"
        require([compiler, "build"], app)
        require([app / "build" / ("demo" + suffix)], root, "42")
        native = root / "55_native_package" / "native_math" / "native"
        provider = make_archive(native)
        if sys.platform == "darwin":
            # The macOS driver accepts dylibs. Only edit the disposable manifest.
            manifest = native.parent / "meo.toml"
            manifest.write_text(manifest.read_text().replace("api.a", provider.name))
        app = root / "55_native_package" / "app"
        require([compiler, "build"], app)
        require([app / "build" / ("nativeapp" + suffix)], root, "42")
        print("PASS examples 49-77, 81-87, and 91-92", flush=True)


if __name__ == "__main__":
    main()
