#!/usr/bin/env python3
"""Run Vo4 regression tests and allocation cleanup probes."""

import argparse
import atexit
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"
HARNESS = Path(__file__).resolve().parent
sys.path.insert(0, str(FIXTURES))
sys.path.insert(0, str(ROOT / "scripts"))
from compiler_sources import sources
from test_support import install_windows_clang_probe_config, run_command


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=ROOT / "dist" / "vo4c.exe")
    parser.add_argument("--test-case", nargs="*", help="Run only the named runtime cases")
    parser.add_argument("--clang", type=Path, help="Compile runtime cases with this Windows Clang")
    parser.add_argument("--sysroot", type=Path, help="MinGW sysroot for the Windows Clang backend")
    args = parser.parse_args()
    if bool(args.clang) != bool(args.sysroot):
        parser.error("--clang and --sysroot must be supplied together")
    if args.clang and sys.platform != "win32":
        parser.error("--clang runtime tests currently require Windows")
    if args.clang:
        args.clang = args.clang.resolve()
        args.sysroot = args.sysroot.resolve()
    focused = args.test_case is not None
    if focused and (not args.test_case or any(not name.strip() for name in args.test_case)):
        parser.error("TestCase must contain at least one non-empty case name")
    compiler = args.compiler.resolve()
    clang = args.clang or ROOT / "dist" / "llvm" / "bin" / "clang.exe"
    sysroot = args.sysroot or ROOT / "dist" / "mingw"
    cc = clang.resolve()
    atexit.register(install_windows_clang_probe_config(cc, sysroot))
    includes = [part for path in ("compiler/include", "compiler/src", "compiler/src/driver",
                                   "compiler/runtime", "third_party/tomlc17")
                for part in ("-I", ROOT.joinpath(*path.split("/")))]
    units = [ROOT / "compiler" / "src" / "compiler.c"]
    units += [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
    with tempfile.TemporaryDirectory(prefix="vo4-tests-") as directory:
        scratch = Path(directory)
        shutil.copyfile(FIXTURES / "allocation_probe.c", scratch / "probe.c")

        def checked(command, expected=None):
            status, text = run_command(command, scratch)
            if status or (expected is not None and text != expected):
                raise RuntimeError(f"Command {command} failed ({status}): {text}")
            return text

        def python(script, *arguments):
            command = [sys.executable, "-B", str(script), *(str(value) for value in arguments)]
            result = subprocess.run(command, cwd=scratch)
            if result.returncode:
                raise RuntimeError(f"Test {script.name} failed ({result.returncode})")

        accounting = scratch / "allocation-accounting-probe.exe"
        checked([cc, "-DALLOCATION_PROBE_SELF_TEST", "-o", accounting, "probe.c"])
        checked([accounting], "")
        status, text = run_command([accounting, "leak"], scratch)
        if status != 98 or "live allocation at exit: 7 bytes" not in text or "1 blocks, 7 bytes live" not in text:
            raise RuntimeError(f"Allocation accounting probe did not detect the intentional leak: {text}")
        print("PASS allocation accounting detects intentional leaks", flush=True)

        if not focused:
            python(FIXTURES / "windows_link_selection.py", "--compiler", compiler)
            python(FIXTURES / "windows_clang_backend_tests.py", "--compiler", compiler)
            python(HARNESS / "check_default_bindings.py", "--stdlib", compiler.parent / "stdlib")
            python(HARNESS / "check_text_boundary.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "check_phase9_package_replacement.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "check_join_binding.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "check_template_bindings.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "check_scalar_bindings.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "check_ready_factory.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "check_provider_catalog.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "stdlib_distribution.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "standard_package_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "package_independence_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "scoped_buffer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_contract_tests.py", "--compiler", compiler, "--cc", cc)
            manifest = scratch / "package-manifest-probe.exe"
            checked([cc, "-std=c99", *includes, "-o", manifest, FIXTURES / "package_manifest_probe.c",
                     ROOT / "compiler" / "src" / "driver" / "common" / "package_manifest.c",
                     ROOT / "third_party" / "tomlc17" / "tomlc17.c"])
            text = checked([manifest, ROOT / "stdlib"])
            if "PASS package manifest schema" not in text:
                raise RuntimeError(f"Package manifest probe failed: {text}")
            print("PASS package manifest schema", flush=True)
            scope = scratch / "package-scope-probe.exe"
            scoped_exe = scratch / "package-scope.exe"
            checked([cc, "-std=c99", *includes, "-o", scope, FIXTURES / "package_scope_probe.c", *units])
            checked([scope, "package-scope.c"], "")
            checked([cc, "-std=c99", "-I", ROOT / "stdlib", "-o", scoped_exe, "package-scope.c"])
            checked([scoped_exe], "42")
            status, text = run_command([scope, "package-scope.c", "missing"], scratch)
            if status != 1 or "could not resolve module 'b'" not in text:
                raise RuntimeError(f"Package scope rejection failed: {text}")
            print("PASS package-scoped module identities", flush=True)
            generic = scratch / "generic-pattern-probe.exe"
            checked([cc, "-std=c99", *includes, "-o", generic, FIXTURES / "generic_pattern_probe.c", *units])
            checked([generic], "")
            print("PASS generic type patterns", flush=True)
            python(FIXTURES / "package_build_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "library_package_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_scratch_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "weak_collection_switch_tests.py", "--compiler", compiler)
            switch = scratch / "weak-collection-switch-probe.exe"
            checked([cc, "-std=c99", *includes, "-o", switch, FIXTURES / "weak_collection_switch_probe.c", *units])
            checked([switch])
            print("PASS weak collection switch API resets", flush=True)
            python(HARNESS / "class_copy.py", "--compiler", compiler, "--save", scratch / "class-copy")
            python(FIXTURES / "external_declaration_tests.py", "--compiler", compiler)
            python(FIXTURES / "native_struct_integer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_struct_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "generic_matrix.py", "--compiler", compiler)
            python(HARNESS / "runtime_owner_operations.py", "--compiler", compiler)
            python(FIXTURES / "native_type_capability_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_typed_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_resource_flow_tests.py", "--compiler", compiler)
            python(FIXTURES / "native_owned_out_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_release_status_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_transfer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_opaque_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_struct_cstring_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_struct_c_integer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_struct_char4_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_scalar_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_struct_value_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "native_struct_nested_tests.py", "--compiler", compiler, "--cc", cc)
            for name in ("native_header", "native_library", "native_pointer", "native_buffer", "native_integer",
                         "native_resource", "native_view", "native_owner_returns", "native_string",
                         "native_borrowed_string", "utf8_streaming", "string_method"):
                arguments = ["--compiler", compiler, "--cc", cc]
                if name in ("native_header", "native_library") and args.clang:
                    arguments += ["--clang", args.clang, "--sysroot", args.sysroot]
                python(FIXTURES / (name + "_tests.py"), *arguments)
            python(FIXTURES / "flags_tests.py", "--compiler", compiler)
            for name in ("filesystem", "console_input", "process_arguments", "cli_status"):
                python(FIXTURES / (name + "_tests.py"), "--compiler", compiler, "--cc", cc)
            checked([compiler, "--emit-c", FIXTURES / "phase96_scalar.vo4", "program.c"])
            numeric = scratch / "numeric-conversion-probe.exe"
            checked([cc, "-std=c99", "-I", scratch, "-o", numeric, FIXTURES / "numeric_conversion_probe.c"])
            expected = "PASS numeric conversion boundaries and rounding modes"
            checked([numeric], expected)
            print(expected, flush=True)
            text = checked([numeric, "locale"])
            if text not in (expected, "SKIP comma-decimal locale unavailable"):
                raise RuntimeError(f"Numeric conversion locale probe failed: {text}")
            print(text if text.startswith("SKIP") else "PASS locale-independent float formatting and parsing", flush=True)
            for name in ("filesystem_write", "filesystem_save", "filesystem_mutation",
                         "filesystem_directory", "filesystem_removal"):
                python(FIXTURES / (name + "_tests.py"), "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "generic_package_tests.py", "--compiler", compiler)
            python(FIXTURES / "example_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "test_selection_tests.py", "--compiler", compiler)
            python(FIXTURES / "test_generate_unicode_case.py")
            print("PASS Python Unicode generator tests", flush=True)
            python(FIXTURES / "char4_runtime_probe.py", "--compiler", compiler, "--cc", cc,
                   "--sysroot", args.sysroot or ROOT / "dist" / "mingw")
        arguments = ["--compiler", compiler, "--scratch", scratch]
        if args.clang:
            arguments += ["--clang", args.clang, "--sysroot", args.sysroot]
        else:
            arguments += ["--cc", cc]
        if focused:
            arguments += ["--test-case", *args.test_case]
        python(HARNESS / "run_runtime_cases.py", *arguments)
        if not focused:
            python(HARNESS / "run_probes.py", "--compiler", compiler, "--cc", cc, "--scratch", scratch)
            python(HARNESS / "run_rejection_tests.py", "--compiler", compiler, "--scratch", scratch)


if __name__ == "__main__":
    main()
