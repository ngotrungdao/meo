#!/usr/bin/env python3
"""Run Meo regression tests and allocation cleanup probes."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import atexit
import shutil
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"
HARNESS = TESTS

from compiler_sources import sources
from tests.support.test_support import install_windows_clang_probe_config, run_command


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, default=ROOT / "dist" / "meo.exe")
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
    includes = [part for path in ("compiler/include", "compiler/src", "driver",
                                   "runtime", "third_party/tomlc17")
                for part in ("-I", ROOT.joinpath(*path.split("/")))]
    units = [ROOT / "compiler" / "src" / "core" / "compiler.c"]
    units += [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
    with tempfile.TemporaryDirectory(prefix="meo-tests-") as directory:
        scratch = Path(directory)
        shutil.copyfile(FIXTURES / "memory/allocations/providers/allocation_probe.c", scratch / "probe.c")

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
            python(FIXTURES / "platform/windows/windows_link_selection.py", "--compiler", compiler)
            python(FIXTURES / "platform/windows/windows_clang_backend_tests.py", "--compiler", compiler)
            python(HARNESS / "interop/bindings/check_default_bindings.py", "--stdlib", compiler.parent / "stdlib")
            python(HARNESS / "stdlib/utilities/check_text_boundary.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "language/modules/check_package_replacement.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "interop/bindings/check_join_binding.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "interop/bindings/check_template_bindings.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "interop/bindings/check_scalar_bindings.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "concurrency/tasks/check_ready_factory.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "stdlib/packages/check_provider_catalog.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "stdlib/packages/stdlib_distribution.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "stdlib/packages/standard_package_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "stdlib/packages/package_independence_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "language/ownership/scoped_buffer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_contract_tests.py", "--compiler", compiler, "--cc", cc)
            manifest = scratch / "package-manifest-probe.exe"
            checked([cc, "-std=c99", *includes, "-o", manifest, FIXTURES / "stdlib/packages/providers/package_manifest_probe.c",
                     ROOT / "driver" / "common" / "package_manifest.c",
                     ROOT / "third_party" / "tomlc17" / "tomlc17.c"])
            text = checked([manifest, ROOT / "stdlib"])
            if "PASS package manifest schema" not in text:
                raise RuntimeError(f"Package manifest probe failed: {text}")
            print("PASS package manifest schema", flush=True)
            scope = scratch / "package-scope-probe.exe"
            scoped_exe = scratch / "package-scope.exe"
            checked([cc, "-std=c99", *includes, "-o", scope, FIXTURES / "stdlib/packages/providers/package_scope_probe.c", *units])
            checked([scope, "package-scope.c"], "")
            checked([cc, "-std=c99", "-I", ROOT / "stdlib", "-o", scoped_exe, "package-scope.c"])
            checked([scoped_exe], "42")
            status, text = run_command([scope, "package-scope.c", "missing"], scratch)
            if status != 1 or "could not resolve module 'b'" not in text:
                raise RuntimeError(f"Package scope rejection failed: {text}")
            print("PASS package-scoped module identities", flush=True)
            generic = scratch / "generic-pattern-probe.exe"
            checked([cc, "-std=c99", *includes, "-o", generic, FIXTURES / "language/generics/providers/generic_pattern_probe.c", *units])
            checked([generic], "")
            print("PASS generic type patterns", flush=True)
            python(FIXTURES / "stdlib/packages/package_build_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "stdlib/packages/library_package_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_scratch_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "language/ownership/weak_collection_switch_tests.py", "--compiler", compiler)
            switch = scratch / "weak-collection-switch-probe.exe"
            checked([cc, "-std=c99", *includes, "-o", switch, FIXTURES / "language/ownership/providers/weak_collection_switch_probe.c", *units])
            checked([switch])
            print("PASS weak collection switch API resets", flush=True)
            python(HARNESS / "language/classes/class_copy.py", "--compiler", compiler, "--save", scratch / "class-copy")
            python(FIXTURES / "interop/providers/external_declaration_tests.py", "--compiler", compiler)
            python(FIXTURES / "interop/providers/native_struct_integer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_struct_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(HARNESS / "language/generics/generic_matrix.py", "--compiler", compiler)
            python(HARNESS / "language/ownership/runtime_owner_operations.py", "--compiler", compiler)
            python(FIXTURES / "interop/providers/native_type_capability_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_typed_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/resources/native_resource_flow_tests.py", "--compiler", compiler)
            python(FIXTURES / "interop/providers/native_owned_out_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/resources/native_release_status_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/resources/native_transfer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_opaque_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_struct_cstring_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_struct_c_integer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_struct_char4_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_scalar_pointer_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_struct_value_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "interop/providers/native_struct_nested_tests.py", "--compiler", compiler, "--cc", cc)
            for name in (
                "interop/projects/native_header_tests.py",
                "interop/projects/native_library_tests.py",
                "interop/providers/native_pointer_tests.py",
                "interop/providers/native_buffer_tests.py",
                "interop/providers/native_integer_tests.py",
                "interop/resources/native_resource_tests.py",
                "interop/providers/native_view_tests.py",
                "interop/providers/native_owner_returns_tests.py",
                "interop/providers/native_string_tests.py",
                "interop/providers/native_borrowed_string_tests.py",
                "language/text/utf8_streaming_tests.py",
                "language/classes/string_method_tests.py",
            ):
                arguments = ["--compiler", compiler, "--cc", cc]
                if Path(name).stem in ("native_header_tests", "native_library_tests") and args.clang:
                    arguments += ["--clang", args.clang, "--sysroot", args.sysroot]
                python(TESTS / name, *arguments)
            python(FIXTURES / "tooling/cli/flags_tests.py", "--compiler", compiler)
            for name in (
                "stdlib/filesystem/filesystem_tests.py",
                "stdlib/process/console_input_tests.py",
                "stdlib/process/process_arguments_tests.py",
                "tooling/cli/cli_status_tests.py",
            ):
                python(TESTS / name, "--compiler", compiler, "--cc", cc)
            checked([compiler, "--emit-c", FIXTURES / "language/expressions/runtime/phase96_scalar.meo", "program.c"])
            numeric = scratch / "numeric-conversion-probe.exe"
            checked([cc, "-std=c99", "-I", scratch, "-o", numeric, FIXTURES / "language/numbers/providers/numeric_conversion_probe.c"])
            expected = "PASS numeric conversion boundaries and rounding modes"
            checked([numeric], expected)
            print(expected, flush=True)
            text = checked([numeric, "locale"])
            if text not in (expected, "SKIP comma-decimal locale unavailable"):
                raise RuntimeError(f"Numeric conversion locale probe failed: {text}")
            print(text if text.startswith("SKIP") else "PASS locale-independent float formatting and parsing", flush=True)
            for name in (
                "stdlib/filesystem/filesystem_write_tests.py",
                "stdlib/filesystem/filesystem_save_tests.py",
                "stdlib/filesystem/filesystem_mutation_tests.py",
                "stdlib/filesystem/filesystem_directory_tests.py",
                "stdlib/filesystem/filesystem_removal_tests.py",
            ):
                python(TESTS / name, "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "stdlib/packages/generic_package_tests.py", "--compiler", compiler)
            python(FIXTURES / "tooling/cli/example_tests.py", "--compiler", compiler, "--cc", cc)
            python(FIXTURES / "tooling/cli/test_selection_tests.py", "--compiler", compiler)
            python(FIXTURES / "language/text/test_generate_unicode_case.py")
            print("PASS Python Unicode generator tests", flush=True)
            python(FIXTURES / "language/text/char4_runtime_probe.py", "--compiler", compiler, "--cc", cc,
                   "--sysroot", args.sysroot or ROOT / "dist" / "mingw")
        arguments = ["--compiler", compiler, "--scratch", scratch]
        if args.clang:
            arguments += ["--clang", args.clang, "--sysroot", args.sysroot]
        else:
            arguments += ["--cc", cc]
        if focused:
            arguments += ["--test-case", *args.test_case]
        python(HARNESS / "runtime/cases/run_runtime_cases.py", *arguments)
        if not focused:
            python(HARNESS / "compiler/probes/run_probes.py", "--compiler", compiler, "--cc", cc, "--scratch", scratch)
            python(HARNESS / "language/diagnostics/run_rejection_tests.py", "--compiler", compiler, "--scratch", scratch)


if __name__ == "__main__":
    main()
