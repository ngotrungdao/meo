#!/usr/bin/env python3
"""Focused generated C-export shared-library and client checks; opt in to sanitizers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
FIXTURES = ROOT / "tests"
from compiler_sources import sources


def missing_injection_diagnostic(sweep):
    return "MEO allocation ledger: missing injection in %s sweep" % sweep


def validate_result(result, expect=0, contains=None, diagnostic=None):
    """Ordinary results, including ledger controls, must be sanitizer-clean.

    Deliberate sanitizer faults use the separate fault() path below.
    """
    streams = (result.stdout, result.stderr)
    if (result.returncode != expect or
            (contains and not any(contains in stream for stream in streams)) or
            (diagnostic is not None and
             not any(diagnostic in stream.splitlines() for stream in streams)) or
            any(marker in stream for stream in streams for marker in
                ("AddressSanitizer", "UndefinedBehaviorSanitizer", "runtime error:",
                 "LeakSanitizer"))):
        raise RuntimeError("Command %r exited %s (expected %s, diagnostic %r):"
                           "\nstdout:\n%s\nstderr:\n%s" %
                           (result.args, result.returncode, expect, diagnostic, *streams))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", required=True, help="host Clang executable")
    parser.add_argument("--sanitizers", action="store_true", help="enable ASan/UBSan (Linux/macOS)")
    args = parser.parse_args()
    windows = os.name == "nt"
    mac = sys.platform == "darwin"
    if not (windows or mac or sys.platform.startswith("linux")):
        parser.error("unsupported host")
    if windows and args.sanitizers:
        parser.error("Windows shared-library sanitizer lane not implemented; use the non-sanitized lane")
    cc = str(Path(args.cc).resolve())
    base = [cc, "-I", ROOT / "stdlib"]
    if windows:
        bundle = Path(cc).parent.parent.parent
        base += ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 "--sysroot=" + str(bundle / "mingw"),
                 "--ld-path=" + str(bundle / "llvm" / "bin" / "ld.lld.exe"),
                 "-rtlib=libgcc", "-static"]
    flags = (["-fsanitize=address,undefined", "-fno-omit-frame-pointer",
              "-fno-sanitize-recover=all", "-g", "-O0"] if args.sanitizers else [])
    env = dict(os.environ)
    if args.sanitizers:
        env["ASAN_OPTIONS"] = "detect_leaks=" + ("0" if mac else "1") + ":halt_on_error=1"
        env["UBSAN_OPTIONS"] = "halt_on_error=1:print_stacktrace=1"
        print("ASan/UBSan enabled; " + ("macOS LSan disabled" if mac else "Linux LSan enabled"), flush=True)
    else:
        print("NON-SANITIZED regression; no sanitizer evidence", flush=True)

    with tempfile.TemporaryDirectory(prefix="meo-c-export-sanitizers-") as directory:
        root = Path(directory)
        if windows:
            env["PATH"] = str(root) + os.pathsep + env.get("PATH", "")
        elif not mac:
            env["LD_LIBRARY_PATH"] = str(root)
        else:
            for key in list(env):
                if key.startswith("DYLD_"):
                    del env[key]

        def run(command, expect=0, contains=None, diagnostic=None):
            command = [str(x) for x in command]
            result = subprocess.run(command, cwd=root, env=env, stdout=subprocess.PIPE,
                                    stderr=subprocess.PIPE, encoding="utf-8", errors="replace", timeout=180)
            validate_result(result, expect, contains, diagnostic)
            return result

        def fault(command, diagnostic):
            result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    encoding="utf-8", errors="replace", timeout=60)
            text = result.stdout + result.stderr
            if result.returncode == 0 or diagnostic not in text:
                raise RuntimeError("Negative control %r exited %s without %r:\n%s" %
                                   (command, result.returncode, diagnostic, text))
            print("PASS child negative control: " + diagnostic, flush=True)

        includes = [ROOT / "compiler" / "include", ROOT / "compiler" / "src",
                    ROOT / "runtime"]
        units = [p for group in ("core", "sema", "frontend", "codegen") for p in sources(group)]
        probe = root / ("compiler.exe" if windows else "compiler")
        run([*base, "-std=c99", *[x for p in includes for x in ("-I", p)],
             FIXTURES / "stdlib/packages/providers/c_library_compiler_probe.c", ROOT / "compiler" / "src" / "core" / "compiler.c",
             *units, "-o", probe, *([] if windows else ["-lm"])])

        def generate(source, source_path=None):
            run([probe, source, root / "library.c", root / "generated.h",
                 root / "declarations.c", root / "symbols.txt",
                 *([source_path] if source_path else [])])

        libname = "exports.dll" if windows else "libexports.dylib" if mac else "libexports.so"
        library = root / libname
        shared = ["-dynamiclib"] if mac else ["-shared"]
        if not windows:
            shared += ["-fPIC"]
        libs = [] if windows else ["-pthread", "-lm"]
        rpath = ["-Wl,-rpath," + str(root)] if not windows else []
        exe_suffix = ".exe" if windows else ""

        def build_client(name, source, standard, extra=(), link=True):
            exe = root / (name + exe_suffix)
            run([*base, "-std=" + standard, *flags, "-I", root, *extra, source,
                 *([library, *rpath] if link else []), "-o", exe,
                 *(["-ldl"] if not link and not windows and not mac else [])])
            return exe

        generate(FIXTURES / "interop/export/runtime/c_exports.meo")
        # The allocation fixture wraps the actual generated translation unit in
        # the shared image; controls are exported only by this test image.
        run([*base, "-std=c99", *flags, *shared, "-DMEO_RUNTIME_VALIDATE",
             "-DMEO_ALLOCATION_LIBRARY", "-I", root,
             FIXTURES / "interop/export/providers/c_export_allocation_probe.c", "-o", library, *libs])
        if args.sanitizers:
            symbols = run(["nm", "-u", library]).stdout
            if "__asan_" not in symbols or "__ubsan_" not in symbols:
                raise RuntimeError("Shared library missing ASan/UBSan instrumentation symbols:\n" + symbols)
            print("PASS shared image references ASan and UBSan instrumentation", flush=True)
            source = root / "fault.c"
            source.write_text("int meo_test_asan_fault(void);\n"
                              "int main(void) { return meo_test_asan_fault(); }\n", encoding="ascii")
            fault([build_client("fault", source, "c11")], "AddressSanitizer: heap-use-after-free")
            source.write_text("int meo_test_ubsan_fault(void);\n"
                              "int main(void) { return meo_test_ubsan_fault(); }\n", encoding="ascii")
            fault([build_client("ubsan-fault", source, "c11")], "runtime error: signed integer overflow")
            if not mac:
                source.write_text("#include <stdlib.h>\nint main(void) { "
                                  "void *p = malloc(37); if (!p) return 2; "
                                  "((volatile char *)p)[0] = 1; return 0; }\n", encoding="ascii")
                fault([build_client("leak", source, "c11", link=False)],
                      "LeakSanitizer: detected memory leaks")

        run([build_client("linked", FIXTURES / "interop/export/providers/c_export_link_consumer.c", "c11")])
        (root / "exports.h").write_bytes((root / "generated.h").read_bytes())
        run([build_client("cpp", FIXTURES / "interop/export/providers/c_export_header_cpp.cpp", "c++11")])
        dynamic = build_client("dynamic", FIXTURES / "interop/export/providers/c_export_consumer.c", "c99", link=False)
        run([dynamic, library], contains="PASS C consumer: contexts, exports, exceptions and fatal cleanup")
        allocation = build_client("allocation", FIXTURES / "interop/export/providers/c_export_allocation_probe.c", "c99",
                                  extra=["-DMEO_ALLOCATION_CLIENT"])
        run([allocation])
        standalone = build_client("allocation-standalone", FIXTURES / "interop/export/providers/c_export_allocation_probe.c",
                                  "c99", extra=["-DMEO_RUNTIME_VALIDATE", *libs], link=False)
        run([standalone])
        for mode, executable in (("shared", allocation), ("standalone", standalone)):
            for sweep, name in enumerate(("greet", "two_buffers", "label_buffer"), 1):
                run([executable, "--disable-injection=" + str(sweep)], expect=15 + sweep,
                    diagnostic=missing_injection_diagnostic(name))
                print("PASS %s child rejects disabled injection: %s" % (mode, name), flush=True)
        print("PASS C/C++ shared exports, poison cleanup and shared allocation-failure ledger", flush=True)

        # Exercise the typed-output path in the generated image itself.  The
        # standalone allocation probe includes exactly this translation unit.
        generate(FIXTURES / "interop/export/runtime/c_exports_structs.meo", "structexports/structexports.meo")
        (root / "structexports.h").write_bytes((root / "generated.h").read_bytes())
        (root / "generated.c").write_bytes((root / "library.c").read_bytes())
        run([*base, "-std=c99", *flags, "-O2", *shared, "-DMEO_LIBRARY_RUNTIME",
             "-DMEO_RUNTIME_VALIDATE", root / "library.c", "-o", library, *libs])
        if args.sanitizers:
            symbols = run(["nm", "-u", library]).stdout
            if "__asan_" not in symbols or "__ubsan_" not in symbols:
                raise RuntimeError("Typed-array shared image lacks sanitizer instrumentation:\n" + symbols)
        for source, standard in (("c_export_struct_consumer.c", "c11"),
                                 ("c_export_struct_consumer.cpp", "c++11")):
            client = build_client("typed-" + source, input_path(source), standard,
                                  extra=["-O2"])
            run([client])
        client = build_client("typed-threads", FIXTURES / "interop/export/providers/c_export_array_threads_consumer.c",
                              "c11", extra=["-O2", *([] if windows else ["-pthread"])])
        run([client])
        for standard, extra in (("c11", []), ("c++11", ["-x", "c++"])):
            client = build_client("typed-dynamic-" + standard,
                                  FIXTURES / "interop/export/providers/c_export_array_dynamic_consumer.c", standard,
                                  extra=["-O2", *extra], link=False)
            run([client, library], contains="PASS C/C++ dynamic typed-array consumer")
        sweep = build_client("typed-allocation", FIXTURES / "interop/export/providers/c_export_array_allocation_probe.c",
                             "c11", extra=["-O2", *libs], link=False)
        run([sweep], contains="PASS typed array result allocation-failure sweep")
        print("PASS optimized typed-array output image, C/C++ clients and allocation sweep", flush=True)

        generate(FIXTURES / "interop/export/runtime/c_export_strings.meo", "structexports/structexports.meo")
        run([probe, FIXTURES / "interop/export/runtime/c_export_strings_inout_reject.meo", root / "reject.c",
             root / "reject.h", root / "reject_declarations.c", root / "reject_symbols.txt",
             "structexports/structexports.meo"], expect=1,
            contains="c_array_inout does not yet support string elements")
        (root / "structexports.h").write_bytes((root / "generated.h").read_bytes())
        (root / "generated.c").write_bytes((root / "library.c").read_bytes())
        run([*base, "-std=c99", *flags, "-O2", *shared, "-DMEO_LIBRARY_RUNTIME",
             "-DMEO_RUNTIME_VALIDATE", root / "library.c", "-o", library, *libs])
        for standard, source in (("c11", "c_export_strings_consumer.c"),
                                 ("c++11", "c_export_strings_consumer.cpp")):
            client = build_client("strings-" + standard, input_path(source),
                                  standard, extra=["-O2"])
            run([client])
        sweep = build_client("strings-allocation", FIXTURES / "interop/export/providers/c_export_strings_allocation.c",
                             "c11", extra=["-O2", *libs], link=False)
        run([sweep], contains="PASS string array allocation-failure sweep")
        run([*base, "-std=c99", *flags, "-O2", *shared, "-DMEO_STRING_ALLOCATION_LIBRARY",
             "-I", root, FIXTURES / "interop/export/providers/c_export_strings_allocation.c", "-o", library, *libs])
        if args.sanitizers:
            symbols = run(["nm", "-u", library]).stdout
            if "__asan_" not in symbols or "__ubsan_" not in symbols:
                raise RuntimeError("String-array shared image lacks sanitizer instrumentation:\n" + symbols)
        sweep = build_client("strings-shared-allocation",
                             FIXTURES / "tooling/cli/providers/c_export_strings_allocation_client.c", "c11")
        run([sweep], contains="PASS string array allocation-failure sweep")
        print("PASS string arrays C/C++ and allocation sweep", flush=True)

        generate(FIXTURES / "interop/abi/abi_v2" / "exports.meo")
        run([*base, "-std=c99", *flags, *shared, "-DMEO_LIBRARY_RUNTIME",
             "-DMEO_RUNTIME_VALIDATE", root / "library.c", "-o", library, *libs])
        if args.sanitizers:
            symbols = run(["nm", "-u", library]).stdout
            if "__asan_" not in symbols or "__ubsan_" not in symbols:
                raise RuntimeError("Baseline shared image lacks sanitizer instrumentation:\n" + symbols)
        for source, standard in (("client.c", "c11"), ("client.cpp", "c++11")):
            client = build_client("baseline-" + source, FIXTURES / "interop/abi/abi_v2" / source, standard,
                                  extra=["-I", FIXTURES / "interop/abi/abi_v2"])
            run([client])
        print("PASS frozen ABI v2 C/C++ clients against generated shared image", flush=True)

        # Extend a temporary copy only: the frozen source/header/client remain unchanged.
        upgraded = root / "upgraded.meo"
        upgraded.write_text((FIXTURES / "interop/abi/abi_v2" / "exports.meo").read_text(encoding="utf-8") +
                            "\nexport \"C\" void string_output(c_array_out weak List<string> values) "
                            "{ values?.add(\"new\"); }\n", encoding="utf-8")
        generate(upgraded)
        if "#define meo_p7_exports_ABI_VERSION UINT32_C(0x00020002)" not in (
                root / "generated.h").read_text(encoding="utf-8"):
            raise RuntimeError("String-array upgrade did not advertise ABI 2.2")
        run([*base, "-std=c99", *flags, *shared, "-DMEO_LIBRARY_RUNTIME",
             "-DMEO_RUNTIME_VALIDATE", root / "library.c", "-o", library, *libs])
        for source, standard in (("client.c", "c11"), ("client.cpp", "c++11")):
            client = build_client("upgraded-" + source, FIXTURES / "interop/abi/abi_v2" / source, standard,
                                  extra=["-I", FIXTURES / "interop/abi/abi_v2"])
            run([client])
        print("PASS frozen ABI v2 clients against ABI 2.2 string-array image", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
        print(error, file=sys.stderr)
        sys.exit(1)
