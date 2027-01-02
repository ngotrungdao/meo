#!/usr/bin/env python3
"""Exercise native header validation and linking."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.support.test_support import build_windows_coff_archive, find_archiver, run_command, windows_clang_environment


CASES = (
    ("absent", "#include <stdint.h>", "C header declaration validation failed"),
    ("result", "#include <stdint.h>\ndouble add(int64_t, int64_t);", "C header signature validation failed"),
    ("argument", "#include <stdint.h>\nint64_t add(int64_t, double);", "C header signature validation failed"),
    ("arity", "#include <stdint.h>\nint64_t add(int64_t);", "C header signature validation failed"),
    ("unprototyped", "#include <stdint.h>\nint64_t add();", "must have a fixed-arity prototype"),
    ("variadic", "#include <stdint.h>\nint64_t add(int64_t, ...);", "C header signature validation failed"),
    ("variable", "#include <stdint.h>\nextern int64_t add;", "C header signature validation failed"),
    ("static", "#include <stdint.h>\nstatic int64_t add(int64_t, int64_t);", "C header signature validation failed"),
    ("inline", "#include <stdint.h>\nstatic inline int64_t add(int64_t a, int64_t b) { return a + b; }",
     "C header external linkage validation failed"),
    ("definition", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a + b; }",
     "C header external linkage validation failed"),
    ("macro", "#include <stdint.h>\n#define add(a,b) ((a)+(b))", "C header declaration validation failed"),
)


def check_clang_staging(root, repository, clang, sysroot, cc):
    driver = repository / "driver"
    probe = root / "clang-staging-probe.exe"
    flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
             f"--sysroot={sysroot}", f"--ld-path={clang.parent / 'ld.lld.exe'}", "-rtlib=libgcc", "-static"]
    clang_env = windows_clang_environment(clang)
    status, text = run_command(
        [clang, *flags, "-std=c99", "-Wall", "-Wextra", "-Werror", "-o", probe,
         repository / "tests" / "platform/windows/providers/windows_clang_staging_probe.c",
         driver / "host" / "windows" / "clang_staging.c", driver / "toolchain" / "clang_windows.c",
         "-ladvapi32", "-lntdll"], root, clang_env)
    if status:
        raise RuntimeError(f"Could not build private Clang staging probe: {text}")
    parent = root / "staging \u5934"
    parent.mkdir()
    stage_env = dict(clang_env, TEMP=str(parent), TMP=str(parent))
    allocation_probe = root / "clang-staging-allocation-probe.exe"
    status, text = run_command(
        [clang, *flags, "-std=c99", "-Wall", "-Wextra", "-Werror", "-o", allocation_probe,
         repository / "tests" / "platform/windows/providers/windows_clang_stage_allocation_probe.c",
         driver / "toolchain" / "clang_windows.c", "-ladvapi32", "-lntdll"], root, clang_env)
    if status:
        raise RuntimeError(f"Could not build private staging allocation probe: {text}")
    status, text = run_command([allocation_probe], root, stage_env)
    if status or "PASS private source staging" not in text or list(parent.iterdir()):
        raise RuntimeError(f"Private staging allocation failure cleanup failed: {text}")
    backend_probe = root / "clang-backend-allocation-probe.exe"
    status, text = run_command(
        [clang, *flags, "-municode", "-std=c99", "-Wall", "-Wextra", "-Werror", "-o", backend_probe, "-I", repository / "compiler" / "include",
         repository / "tests" / "platform/windows/providers/windows_clang_backend_allocation_probe.c",
         driver / "toolchain" / "clang_windows.c", driver / "native" / "archive" / "native_archive.c",
         "-ladvapi32", "-lntdll"], root, clang_env)
    if status:
        raise RuntimeError(f"Could not build Clang backend allocation probe: {text}")
    backend_env = dict(stage_env, MEO_TEST_CLANG=str(clang), MEO_TEST_LINKER=str(clang.parent / "ld.lld.exe"),
                       MEO_TEST_SYSROOT=str(sysroot))
    status, text = run_command([backend_probe], root, backend_env)
    if status or "PASS Clang executable backend" not in text or list(parent.iterdir()):
        raise RuntimeError(f"Clang backend allocation failure cleanup failed: {text}")
    publication_parent = root / "publication"
    publication_parent.mkdir()
    publication_env = dict(stage_env, MEO_TEST_STAGE_PARENT=str(publication_parent))
    for mode in ("--publish", "--publish-custom"):
        status, text = run_command([probe, mode], root, publication_env)
        if status:
            raise RuntimeError(f"Private library publication or inherited permissions failed: {text}")
    status, text = run_command([probe, "--collision"], root, publication_env)
    if status:
        raise RuntimeError(f"Private library publication collision was not preserved: {text}")
    from compiler_sources import sources
    from tests.stdlib.packages.library_package_tests import pe_exports

    compiler_probe = root / "library-compiler-probe.exe"
    includes = [repository / "compiler" / "include", repository / "compiler" / "src",
                repository / "runtime"]
    units = [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
    status, text = run_command(
        [cc, "-std=c99", *(value for path in includes for value in ("-I", path)),
         "-o", compiler_probe, repository / "tests" / "stdlib/packages/providers/c_library_compiler_probe.c",
         repository / "compiler" / "src" / "core" / "compiler.c", *units], root)
    if status:
        raise RuntimeError(f"Could not build library compiler probe: {text}")
    generated, header = root / "library.c", root / "generated.h"
    status, text = run_command(
        [compiler_probe, repository / "tests" / "interop/export/runtime/c_exports.meo", generated, header,
         root / "declarations.c", root / "symbols.txt"], root)
    if status:
        raise RuntimeError(f"Could not generate Meo library C: {text}")
    # This C host uses the resolver-free snapshot. The private backend runs
    # with an isolated include path, so qualify its standard package headers.
    def installed_header(match):
        path = repository / "stdlib" / match.group(1)
        if not path.is_file() or repository / "stdlib" not in path.resolve().parents:
            raise RuntimeError(f"Missing standard header {path}")
        return f'#include "{path.as_posix()}"'
    generated.write_text(re.sub(r"(?m)^#include <([a-z0-9_]+/native/[^>]+)>", installed_header,
                                generated.read_text(encoding="utf-8")), encoding="utf-8")
    library = root / "library.dll"
    status, text = run_command([backend_probe, generated, header, library], root, backend_env)
    if status:
        raise RuntimeError(f"Clang could not build generated Meo library: {text}")
    expected = set(re.findall(r"^(?:meo_status|uint32_t) (meo_p[A-Za-z0-9_]+)\(",
                              header.read_text(encoding="utf-8"), re.MULTILINE))
    if not expected or pe_exports(library) != expected:
        raise RuntimeError("Clang library exports differ from its generated header")
    for fixture in ("c_export_consumer.c", "c_export_threads_consumer.c"):
        consumer = root / (fixture + ".exe")
        status, text = run_command([cc, "-std=c99", "-o", consumer,
                                    input_path(fixture)], root)
        if status:
            raise RuntimeError(f"Could not build C library consumer: {text}")
        status, text = run_command([consumer, library], root)
        if status or "PASS C consumer:" not in text:
            raise RuntimeError(f"Clang library consumer failed: {text}")
    linked = root / "linked-library-consumer.exe"
    for linker in ([cc, "-std=c99"], [clang, *flags, "-std=c99"]):
        status, text = run_command(
            [*linker, "-I", root, "-o", linked,
             repository / "tests" / "interop/export/providers/c_export_link_consumer.c", library], root, clang_env)
        if status:
            raise RuntimeError(f"Could not link Clang library consumer: {text}")
        status, text = run_command([linked], root)
        if status:
            raise RuntimeError(f"Linked Clang library consumer failed: {text}")
    unicode_library = root / "m\u00e8o.dll"
    status, text = run_command([backend_probe, generated, header, unicode_library], root, backend_env)
    if status:
        raise RuntimeError(f"Clang could not build Unicode-named library: {text}")
    status, text = run_command([backend_probe, "--check-library", unicode_library], root, backend_env)
    if status:
        raise RuntimeError(f"Could not load Unicode-named library: {text}")
    bad_header = root / "bad-library.h"
    bad_header.write_text(header.read_text(encoding="utf-8") +
                          "\nuint32_t meo_p7_exports_missing(void);\n", encoding="utf-8")
    rejected = root / "rejected.dll"
    status, text = run_command([backend_probe, generated, bad_header, rejected], root, backend_env)
    if not status or rejected.exists() or "could not verify Clang generated output" not in text:
        raise RuntimeError(f"Clang accepted a library missing a header export: {text}")
    bad_source = root / "bad-library.c"
    bad_source.write_bytes(generated.read_bytes() +
                           b"\n__declspec(dllexport) int unlisted(void) { return 1; }\n")
    status, text = run_command([backend_probe, bad_source, header, rejected], root, backend_env)
    if (not status or rejected.exists() or "could not verify Clang generated object" not in text or
            list(parent.iterdir())):
        raise RuntimeError(f"Clang accepted an unlisted export or left staging files: {text}")
    for leave_file in (False, True):
        if leave_file:
            stage_env["MEO_TEST_STAGE_PARENT"] = str(parent)
        process = subprocess.Popen([str(probe)], cwd=root, env=stage_env, stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8")
        line = process.stdout.readline().strip()
        if not line:
            _, text = process.communicate()
            raise RuntimeError(f"Could not create or verify private staging: {text}")
        stage = Path(line)
        source, output = stage / "input.c", stage / "output.exe"
        try:
            if not stage.is_dir():
                raise RuntimeError("Private staging directory is missing")
            for path in (stage, parent):
                alternate = path.with_name(path.name + "-moved")
                try:
                    path.rename(alternate)
                except OSError:
                    pass
                else:
                    alternate.rename(path)
                    raise RuntimeError(f"Private staging path could be renamed: {path}")
            source.write_text("int main(void) { return 0; }\n", encoding="utf-8")
            status, text = run_command([clang, *flags, source, "-o", output], root, clang_env)
            if status:
                raise RuntimeError(f"Clang could not use private staging: {text}")
            status, text = run_command([output], root)
            if status:
                raise RuntimeError(f"Private staging executable failed: {text}")
        finally:
            if output.exists():
                output.unlink()
            if not leave_file and source.exists():
                source.unlink()
            _, text = process.communicate("\n", timeout=60)
        if leave_file:
            if not process.returncode or "cannot remove private staging directory" not in text or not source.is_file():
                raise RuntimeError(f"Nonempty private staging was not preserved: {text}")
            source.unlink()
            stage.rmdir()
        elif process.returncode or stage.exists():
            raise RuntimeError(f"Private staging cleanup failed: {text}")
    missing_env = dict(stage_env, TEMP=str(parent / "missing"), TMP=str(parent / "missing"))
    missing_env.pop("MEO_TEST_STAGE_PARENT", None)
    status, text = run_command([probe], root, missing_env)
    if not status or "could not prepare private Clang staging directory" not in text:
        raise RuntimeError(f"Invalid private staging parent was not rejected: {text}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--clang", type=Path)
    parser.add_argument("--sysroot", type=Path)
    args = parser.parse_args()
    if bool(args.clang) != bool(args.sysroot):
        parser.error("--clang and --sysroot must be supplied together")
    if args.clang and os.name != "nt":
        parser.error("--clang command tests require Windows")
    reparse_rejection_cases = 0
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    ar = find_archiver(cc) if os.name != "nt" else None
    with tempfile.TemporaryDirectory(prefix="native-header-tests-") as directory:
        root = Path(directory)
        repository = TESTS.parent
        probe = root / "source-build-probe.exe"
        status, text = run_command(
            [cc, "-std=c99", "-I", repository / "compiler" / "include",
             "-I", repository / "driver", "-I", repository / "third_party" / "tomlc17", "-o", probe,
             repository / "tests" / "compiler/analysis/providers/source_build_probe.c",
             repository / "driver" / "common" / "source_build.c"], root)
        if status:
            raise RuntimeError(f"Could not build source coordination probe: {text}")
        status, text = run_command([probe], root)
        if status:
            raise RuntimeError(f"Source coordination probe failed: {text}")
        if os.name == "nt":
            coff_probe = root / "coff-header-probe.exe"
            status, text = run_command(
                [cc, "-std=c99", "-I", repository / "driver",
                 "-o", coff_probe, repository / "tests" / "platform/windows/providers/windows_coff_header_probe.c",
                 repository / "driver" / "target" / "windows_x64.c",
                 repository / "driver" / "native" / "pe-x64" / "native_pe.c",
                 repository / "driver" / "native" / "archive" / "native_archive.c",
                 repository / "driver" / "native" / "elf64" / "native_elf_object.c",
                 repository / "driver" / "native" / "elf64" / "native_header_object.c",
                 repository / "driver" / "common" / "native_symbols.c"], root)
            if status:
                raise RuntimeError(f"Could not build Windows COFF header probe: {text}")
            status, text = run_command([coff_probe], root)
            if status:
                raise RuntimeError(f"Windows COFF header probe failed: {text}")
            toolchain_probe = root / "toolchain-probe.exe"
            status, text = run_command(
                [cc, "-std=c99", "-I", repository / "driver",
                 "-o", toolchain_probe, repository / "tests" / "platform/windows/providers/windows_toolchain_probe.c",
                 repository / "driver" / "toolchain" / "clang_windows.c"], root)
            if status:
                raise RuntimeError(f"Could not build Windows toolchain probe: {text}")
            status, text = run_command([toolchain_probe], root)
            if status:
                raise RuntimeError(f"Windows toolchain probe failed: {text}")
            if args.clang:
                clang = args.clang.resolve()
                clang_env = windows_clang_environment(clang)
                clang_dir = root / "clang \u5934"
                clang_dir.mkdir()
                clang_source = clang_dir / "input.c"
                clang_source.write_text("#include <stdint.h>\nint main(void) { return 0; }\n"
                                        "int wmain(int argc, unsigned short **argv) { return main(); }\n",
                                        encoding="utf-8")
                clang_env.update(MEO_TEST_CLANG=str(clang), MEO_TEST_LINKER=str(clang.parent / "ld.lld.exe"),
                                 MEO_TEST_SYSROOT=str(args.sysroot.resolve()), MEO_TEST_SOURCE=str(clang_source),
                                 MEO_TEST_OBJECT=str(clang_dir / "output.o"),
                                 MEO_TEST_EXECUTABLE=str(clang_dir / "output.exe"))
                hostile_include = root / "hostile-include"
                hostile_include.mkdir()
                (hostile_include / "stdint.h").write_text("#error hostile CPATH was used\n", encoding="utf-8")
                clang_env["CPATH"] = str(hostile_include)
                status, text = run_command(
                    [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={args.sysroot.resolve()}", "-c", clang_source,
                     "-o", clang_dir / "unisolated.o"], root, clang_env)
                if status == 0 or "hostile CPATH was used" not in text:
                    raise RuntimeError(f"Clang CPATH isolation test is not effective: {text}")
                clang_env["LIBRARY_PATH"] = str(root / "hostile-library-path")
                status, text = run_command(
                    [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={args.sysroot.resolve()}", f"--ld-path={clang.parent / 'ld.lld.exe'}",
                     "-rtlib=libgcc", "-static", "-###", clang_source, "-o", clang_dir / "unisolated.exe"],
                    root, clang_env)
                if status or "hostile-library-path" not in text:
                    raise RuntimeError(f"Clang LIBRARY_PATH isolation test is not effective: {text}")
                check_clang_staging(root, repository, clang, args.sysroot.resolve(), cc)
                status, text = run_command([toolchain_probe, "--run-clang"], root, clang_env)
                if status:
                    raise RuntimeError(f"Clang toolchain execution probe failed: {text}")
                status, text = run_command([toolchain_probe, "--compile-generated"], root, clang_env)
                if status:
                    raise RuntimeError(f"Clang executable-object compilation failed: {text}")
                arity_source = clang_dir / "arity.c"
                arity_env = dict(clang_env, MEO_TEST_SOURCE=str(arity_source),
                                 MEO_TEST_OBJECT=str(clang_dir / "arity.o"))
                for name, declaration, expression, expected in (
                    ("fixed", "int f(int, int);", "f(0, 0, 0)", True),
                    ("unprototyped", "int f();", "f(0, 0, 0)", False),
                    ("struct", "struct X { int x; }; int f(struct X);", "f(0, 0)", True),
                    ("unrelated-error", "int f(int);", "f(0, 0) + missing", False),
                ):
                    arity_source.write_text(
                        f"{declaration}\nvoid test(void) {{ (void)({expression}); }} "
                        "// meoarity-error {{too many arguments to function}}\n", encoding="utf-8")
                    status, text = run_command([toolchain_probe, "--verify-arity"], root, arity_env)
                    if (status == 0) != expected:
                        raise RuntimeError(f"Clang arity validation {name!r} failed: {text}")
                clang_header_probe = root / "clang-header-probe.exe"
                driver = repository / "driver"
                status, text = run_command(
                    [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={args.sysroot.resolve()}", f"--ld-path={clang.parent / 'ld.lld.exe'}",
                     "-rtlib=libgcc", "-static", "-std=c99", "-I", driver, "-o", clang_header_probe,
                     repository / "tests" / "platform/windows/providers/windows_clang_header_probe.c",
                     driver / "host" / "windows" / "native_headers.c", driver / "host" / "windows" / "clang_staging.c",
                     driver / "toolchain" / "clang_windows.c",
                     driver / "target" / "windows_x64.c", driver / "native" / "pe-x64" / "native_pe.c",
                     driver / "native" / "archive" / "native_archive.c",
                     driver / "native" / "elf64" / "native_elf_object.c",
                     driver / "native" / "elf64" / "native_header_object.c",
                     driver / "common" / "native_symbols.c", "-ladvapi32", "-lntdll"],
                    root, windows_clang_environment(clang))
                if status:
                    raise RuntimeError(f"Could not build Clang header validation probe: {text}")
                declarations = clang_dir / "declarations.c"
                symbols = clang_dir / "symbols.txt"
                generated = clang_dir / "generated.c"
                header = clang_dir / "header \u5934.h"
                declarations.write_text("extern int64_t add(int64_t, int64_t);\n", encoding="utf-8")
                symbols.write_bytes(b"add 2 1\n")
                generated.write_text("int main(void) { return 0; }\n", encoding="utf-8")
                header_temp = clang_dir / "header-temp"
                header_temp.mkdir()
                nested_header = clang_dir / "nested.h"
                transitive_header = clang_dir / "deep.h"
                nested_header.write_text('#include "deep.h"\n#include <stdint.h>\n', encoding="utf-8")
                transitive_header.write_text("#define MEO_TRANSITIVE_HEADER 1\n", encoding="utf-8")
                header_env = dict(clang_env, MEO_TEST_DECLARATIONS=str(declarations),
                                  MEO_TEST_SYMBOLS=str(symbols), MEO_TEST_GENERATED=str(generated),
                                  MEO_TEST_HEADER=str(header),
                                  MEO_TEST_TRANSITIVE_HEADER=str(transitive_header),
                                  TEMP=str(header_temp), TMP=str(header_temp))
                for name, declaration, error in (
                    *CASES,
                    ("valid", '#include "nested.h"\n#include <stdint.h>\nint64_t add(int64_t, int64_t);', None),
                    ("dllimport", '#include "nested.h"\n#include <stdint.h>\n'
                                  "__declspec(dllimport) int64_t add(int64_t, int64_t);", None),
                ):
                    header.write_text(declaration, encoding="utf-8")
                    status, text = run_command([clang_header_probe], root, header_env)
                    if name == "inline":
                        error = "C header signature validation failed"
                    if ((status == 0) != (error is None) or (error and error not in text) or
                            list(header_temp.iterdir())):
                        raise RuntimeError(f"Clang header validation {name!r} failed: {text}")

                def check_reparse_dependency(link, target, include, target_is_directory=False):
                    try:
                        os.symlink(target, link, target_is_directory=target_is_directory)
                    except (NotImplementedError, OSError):
                        return False
                    try:
                        header.write_text(f'{include}\n#include <stdint.h>\n'
                                          'int64_t add(int64_t, int64_t);', encoding="utf-8")
                        status, text = run_command([clang_header_probe], root, header_env)
                        if (status == 0 or "native header dependency path is a reparse point" not in text or
                                list(header_temp.iterdir())):
                            raise RuntimeError(f"Clang accepted a reparse-point header dependency: {text}")
                    finally:
                        link.unlink()
                    return True

                symlink_header = clang_dir / "linked.h"
                reparse_rejection_cases += int(check_reparse_dependency(
                    symlink_header, transitive_header, '#include "linked.h"'))
                symlink_directory_target = clang_dir / "symlink-target"
                symlink_directory_target.mkdir()
                (symlink_directory_target / "deep.h").write_text("#define MEO_SYMLINK_HEADER 1\n",
                                                                  encoding="utf-8")
                symlink_directory = clang_dir / "linked-directory"
                reparse_rejection_cases += int(check_reparse_dependency(
                    symlink_directory, symlink_directory_target,
                    '#include "linked-directory/deep.h"', True))
                (symlink_directory_target / "deep.h").unlink()
                symlink_directory_target.rmdir()
                header.write_text('#include "nested.h"\n#include <stdint.h>\nint64_t add(int64_t, int64_t);',
                                  encoding="utf-8")
                generated.write_text("invalid generated C\n", encoding="utf-8")
                status, text = run_command([clang_header_probe], root, header_env)
                if (status == 0 or "generated C compile-only validation failed" not in text or
                        list(header_temp.iterdir())):
                    raise RuntimeError(f"Clang generated C validation did not reject invalid C: {text}")
                declarations.write_bytes(
                    b"#define MEO_NEEDS_NATIVE_STRUCT_HEADERS 1\nstruct CPoint;\n"
                    b"extern int64_t add(int64_t, int64_t);\n#ifdef MEO_NATIVE_STRUCT_CHECKS\n"
                    b"typedef char check_point[sizeof(struct CPoint) == 4 ? 1 : -1];\n#endif\n")
                generated.write_bytes(
                    b"/* MEO_NATIVE_HEADER_INCLUDES */\n#ifndef MEO_NATIVE_HEADERS_INCLUDED\n"
                    b"#error missing native headers\n#endif\nint main(void) { return 0; }\n")
                header.write_text('#include "nested.h"\n#include <stdint.h>\nstruct CPoint { int x; };\n'
                                  "int64_t add(int64_t, int64_t);", encoding="utf-8")
                status, text = run_command([clang_header_probe], root, header_env)
                if status or str(header).encode("utf-8") not in generated.read_bytes() or list(header_temp.iterdir()):
                    raise RuntimeError(f"Clang native struct header injection failed: {text}")
                allocation_probe = root / "clang-header-allocation-probe.exe"
                status, text = run_command(
                    [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={args.sysroot.resolve()}", f"--ld-path={clang.parent / 'ld.lld.exe'}",
                     "-rtlib=libgcc", "-static", "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", driver,
                     "-o", allocation_probe, repository / "tests" / "platform/windows/providers/windows_clang_header_allocation_probe.c",
                     driver / "toolchain" / "clang_windows.c",
                     driver / "target" / "windows_x64.c", driver / "native" / "pe-x64" / "native_pe.c",
                     driver / "native" / "archive" / "native_archive.c",
                     driver / "native" / "elf64" / "native_elf_object.c",
                     driver / "native" / "elf64" / "native_header_object.c", "-ladvapi32", "-lntdll"],
                    root, windows_clang_environment(clang))
                if status:
                    raise RuntimeError(f"Could not build Clang header allocation probe: {text}")
                status, text = run_command([allocation_probe], root, header_env)
                if status or "PASS Clang header validation" not in text or list(header_temp.iterdir()):
                    raise RuntimeError(f"Clang header allocation cleanup failed: {text}")
                generated.write_text("int main(void) { return 0; }\n", encoding="utf-8")
                status, text = run_command([clang_header_probe], root, header_env)
                if (status == 0 or "could not include C struct headers in generated C" not in text or
                        list(header_temp.iterdir())):
                    raise RuntimeError(f"Clang native struct injection failure was not cleaned up: {text}")
                generated.write_bytes(
                    b"/* MEO_NATIVE_HEADER_INCLUDES */\n#ifndef MEO_NATIVE_HEADERS_INCLUDED\n"
                    b"#error missing native headers\n#endif\nint main(void) { return 0; }\n")
                header.write_text('#include "nested.h"\n#include <stdint.h>\nstruct CPoint { int64_t x; };\n'
                                  "int64_t add(int64_t, int64_t);", encoding="utf-8")
                status, text = run_command([clang_header_probe], root, header_env)
                if (status == 0 or "C header signature validation failed" not in text or
                        list(header_temp.iterdir())):
                    raise RuntimeError(f"Clang native struct layout mismatch was not rejected: {text}")
                missing_temp = dict(header_env, TEMP=str(header_temp / "missing"), TMP=str(header_temp / "missing"))
                status, text = run_command([clang_header_probe], root, missing_temp)
                if status == 0 or "could not prepare private C header validation files" not in text:
                    raise RuntimeError(f"Clang header validation accepted an invalid staging parent: {text}")
                witness = clang_dir / "witness.tmp"
                witness.write_text(".data\n.quad main\n", encoding="utf-8")
                native_env = dict(clang_env)
                native_env.update(MEO_TEST_WITNESS=str(witness),
                                  MEO_TEST_EXECUTABLE=str(clang_dir / "native-output.exe"))
                native_env.pop("MEO_TEST_ARCHIVE", None)
                status, text = run_command([toolchain_probe, "--native-link"], root, native_env)
                if status:
                    raise RuntimeError(f"Clang native linker command failed: {text}")
                status, text = run_command([clang_dir / "native-output.exe"], root)
                if status:
                    raise RuntimeError(f"Clang native linker output failed: {text}")
                library_source = clang_dir / "library.c"
                library_source.write_text(
                    "#ifndef MEO_LIBRARY_RUNTIME\n#error missing library runtime flag\n#endif\n"
                    "__declspec(dllexport) int fixture(void) { return 42; }\n", encoding="utf-8")
                library_env = dict(clang_env)
                library_env.update(MEO_TEST_SOURCE=str(library_source),
                                   MEO_TEST_OBJECT=str(clang_dir / "library.tmp"),
                                   MEO_TEST_EXECUTABLE=str(clang_dir / "library.dll"), MEO_TEST_LIBRARY="1")
                status, text = run_command([toolchain_probe, "--compile-generated"], root, library_env)
                if status:
                    raise RuntimeError(f"Clang library-object compilation failed: {text}")
                status, text = run_command([toolchain_probe, "--native-link"], root, library_env)
                if status:
                    raise RuntimeError(f"Clang shared-library linker command failed: {text}")
                status, text = run_command(
                    [sys.executable, "-c", "import ctypes, sys; sys.exit(ctypes.CDLL(sys.argv[1]).fixture() != 42)",
                     clang_dir / "library.dll"], root)
                if status:
                    raise RuntimeError(f"Clang shared-library output failed: {text}")
                library_source.write_text("invalid C source\n", encoding="utf-8")
                status, text = run_command([toolchain_probe, "--compile-generated"], root, library_env)
                if not status or "error:" not in text:
                    raise RuntimeError(f"Clang compilation failure was not reported: {text}")
                missing_clang_env = dict(library_env, MEO_TEST_CLANG=str(clang_dir / "missing-clang.exe"))
                status, text = run_command([toolchain_probe, "--compile-generated"], root, missing_clang_env)
                if not status or "could not start bundled Clang" not in text:
                    raise RuntimeError(f"Clang startup failure was not reported: {text}")
                missing_system_root = {key: value for key, value in clang_env.items()
                                       if key.upper() != "SYSTEMROOT"}
                status, text = run_command([toolchain_probe, "--run-clang"], root, missing_system_root)
                if status == 0 or "could not prepare isolated Clang environment" not in text:
                    raise RuntimeError(f"Missing SystemRoot was not rejected: {text}")
                clang_exe = clang_dir / "output.exe"
                previous = clang_exe.read_bytes()
                clang_source.write_text("int main( {\n", encoding="utf-8")
                status, text = run_command([toolchain_probe, "--run-clang"], root, clang_env)
                if status == 0 or clang_exe.read_bytes() != previous:
                    raise RuntimeError(f"Clang compile failure did not preserve the executable: {text}")
            temp_probe = root / "source-temp-probe.exe"
            status, text = run_command(
                [cc, "-std=c99", "-I", repository / "driver",
                 "-o", temp_probe, repository / "tests" / "platform/windows/providers/windows_source_temp_probe.c"], root)
            if status:
                raise RuntimeError(f"Could not build Windows temporary-file probe: {text}")
            status, text = run_command([temp_probe], root)
            if status:
                raise RuntimeError(f"Windows temporary-file probe failed: {text}")
        nested = root / "headers \u5934"
        nested.mkdir()
        source = root / "program.meo"
        output = root / "program.c"
        obj = root / "program.o"
        exe = root / ("program.exe" if os.name == "nt" else "program")
        provider = root / "provider.c"
        provider_object = root / "provider.o"
        library = root / "provider.a"
        header = nested / "api.h"
        second_header = nested / "extra.h"
        source.write_text(
            'import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); void main() { unsafe { print(add(1, 2)); } }',
            encoding="utf-8"
        )
        for name, declaration, error in CASES:
            header.write_text(declaration, encoding="utf-8")
            output.write_text("preserve", encoding="utf-8")
            status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
            if os.name == "nt" and name == "inline":
                error = "C header signature validation failed"
            if status == 0 or error not in text:
                raise RuntimeError(f"Header test '{name}' expected '{error}': {text}")
            if output.read_text(encoding="utf-8") != "preserve":
                raise RuntimeError(f"Header test '{name}' modified the output on failure")

        header.write_text("#include <stdint.h>\nint64_t malloc(int64_t);", encoding="utf-8")
        source.write_text(
            'import std.console { print }; extern "C" int64 malloc(int64 xValue); void main() { unsafe { print(malloc(1)); } }',
            encoding="utf-8"
        )
        output.write_text("preserve", encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", header, source, output], root)
        errors = ("generated C compile-only validation failed",)
        if os.name == "nt":
            errors += ("C header signature validation failed",)
        if status == 0 or not any(error in text for error in errors) or output.read_text(encoding="utf-8") != "preserve":
            raise RuntimeError(f"Generated C compile-only failure was not preserved: {text}")

        if os.name == "nt":
            isolated = root / "isolated"
            isolated.mkdir()
            isolated_compiler = isolated / "meo.exe"
            shutil.copy2(compiler, isolated_compiler)
            shutil.copytree(compiler.parent / "stdlib", isolated / "stdlib")
            header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);", encoding="utf-8")
            source.write_text(
                'import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); void main() { unsafe { print(add(1, 2)); } }',
                encoding="utf-8"
            )
            output.write_text("preserve", encoding="utf-8")
            status, text = run_command([isolated_compiler, "--emit-c", "--c-header", header, source, output], root)
            if status == 0 or "could not start bundled Clang" not in text or output.read_text(encoding="utf-8") != "preserve":
                raise RuntimeError(f"Missing Clang did not fail header validation safely: {text}")
            from tests.stdlib.packages.package_build_tests import junction
            with junction(isolated / "llvm", compiler.parent / "llvm"), \
                 junction(isolated / "mingw", compiler.parent / "mingw"):
                status, text = run_command(
                    [isolated_compiler, "--emit-c", "--c-header", header, source, output], root)
                if status or output.read_text(encoding="utf-8") in ("", "preserve"):
                    raise RuntimeError(f"Clang header validation required the C probe compiler: {text}")

        header.write_text('#include <stdint.h>\n#include "extra.h"\n__declspec(dllimport) int64_t add(int64_t, int64_t);', encoding="utf-8")
        second_header.write_text(
            "#include <stdint.h>\ndouble twice(double);\nfloat half(float);\nint64_t subtract(int64_t, int64_t);\nvoid notify(void);",
            encoding="utf-8"
        )
        source.write_text(
            'import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); extern "C" int64 subtract(int64 aValue, int64 bValue); extern "C" float64 twice(float64 xValue); extern "C" float32 half(float32 xValue); extern "C" void notify(); class Counter { static int64 nValue = 0; static int64 next() { Counter.nValue = Counter.nValue + 1; return Counter.nValue; } } void main() { unsafe { print(add(1, 2)); print(subtract(Counter.next(), Counter.next())); print(twice(2.0)); print(half(3.0)); notify(); } }',
            encoding="utf-8"
        )

        def require(command, error, env=None):
            status, text = run_command(command, root, env)
            if status:
                raise RuntimeError(f"{error}: {text}")
            return text

        require([compiler, "--c-header", header, "--emit-c", "--c-header", second_header, source, output],
                "Valid headers failed")
        require([cc, "-std=c99", "-c", "-o", obj, output], "Generated C did not compile")
        provider.write_text(
            "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a + b; } int64_t subtract(int64_t a, int64_t b) { return a - b; } double twice(double x) { return 2 * x; } float half(float x) { return x / 2; } void notify(void) {}",
            encoding="utf-8"
        )
        if os.name == "nt":
            build_windows_coff_archive(compiler, provider, library, root)
            clang = args.clang.resolve() if args.clang else compiler.parent / "llvm" / "bin" / "clang.exe"
            sysroot = args.sysroot.resolve() if args.sysroot else compiler.parent / "mingw"
            command = [clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
                       f"--sysroot={sysroot}", f"--ld-path={clang.parent / 'ld.lld.exe'}",
                       "-rtlib=libgcc", "-static", "-std=c99", "-I", root, "-o", exe, output, library]
            require(command, "Generated C did not link with a native archive",
                    windows_clang_environment(clang))
        else:
            require([cc, "-std=c99", "-c", "-o", provider_object, provider], "Native test object failed")
            require([ar, "rcs", library, provider_object], "Native test archive failed")
            require([cc, "-o", exe, output, library], "Generated C did not link with a native archive")
        expected = "3\n-1\n4\n1.5"
        text = require([exe], "Generated C execution failed")
        if text != expected:
            raise RuntimeError(f"Generated C produced unexpected output: {text}")
        exe.write_text("previous executable", encoding="utf-8")
        require([compiler, "--c-header", header, "--native-lib", library, source], "Native executable build failed")
        text = require([exe], "Native executable execution failed")
        if text != expected:
            raise RuntimeError(f"Native executable produced unexpected output: {text}")
        source.write_text("void main() {}", encoding="utf-8")
        status, text = run_command([compiler, "--emit-c", "--c-header", nested / "missing.h", source, output], root)
        if status == 0 or "could not read supplied C header" not in text:
            raise RuntimeError(f"Missing explicitly supplied header was not rejected: {text}")
        print(f"PASS native header validation ({len(CASES) + reparse_rejection_cases} rejection cases)")


if __name__ == "__main__":
    main()
