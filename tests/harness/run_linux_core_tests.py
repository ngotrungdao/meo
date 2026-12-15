#!/usr/bin/env python3
"""Exercise the compiler API and cleanup probes on Linux with TinyCC.

This does not build the Windows-specific Vo4 CLI or test unsupported Linux
platform APIs. Pass a separately installed Linux TCC; Windows artifacts are
never modified.
"""

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"
sys.path.insert(0, str(ROOT / "scripts"))
from compiler_sources import sources
from run_probes import COMPILER_GROUPS


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tcc", type=Path, required=True, help="Path to a Linux TinyCC executable")
    parser.add_argument("--asan", action="store_true", help="Sanitize the thread-key failure probe")
    args = parser.parse_args()
    if not sys.platform.startswith("linux"):
        parser.error("Linux is required")
    tcc = args.tcc.resolve()
    if not tcc.is_file() or not os.access(tcc, os.X_OK):
        parser.error(f"TinyCC executable not found or not executable: {tcc}")

    includes = [ROOT / "compiler" / "include", ROOT / "compiler" / "src",
                ROOT / "compiler" / "src" / "driver", ROOT / "compiler" / "runtime",
                ROOT / "third_party" / "tomlc17"]
    flags = [value for path in includes for value in ("-I", path)]
    units = [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
    with tempfile.TemporaryDirectory(prefix="vo4-linux-core-") as directory:
        scratch = Path(directory)

        def run(command, expected=None, status=0, environment=None):
            result = subprocess.run([str(value) for value in command], cwd=scratch,
                                    stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                    encoding="utf-8", errors="replace", env=environment)
            output = result.stdout.rstrip("\r\n")
            if result.returncode != status or (expected is not None and output != expected):
                raise RuntimeError(f"Command {command} failed ({result.returncode}):\n"
                                   f"{result.stdout}{result.stderr}")
            return output, result.stderr

        accounting = scratch / "accounting"
        run([tcc, "-std=c99", "-DALLOCATION_PROBE_SELF_TEST", "-o", accounting,
             FIXTURES / "allocation_probe.c"])
        run([accounting], expected="")
        output, error = run([accounting, "leak"], status=98)
        if "live allocation at exit: 7 bytes" not in error or "1 blocks, 7 bytes live" not in error:
            raise RuntimeError(f"Allocation self-test did not detect the intentional leak: {output}{error}")
        print("PASS Linux allocation accounting detects intentional leaks", flush=True)

        scope, program = scratch / "scope", scratch / "program"
        run([tcc, "-std=c99", *flags, "-o", scope, FIXTURES / "package_scope_probe.c",
             ROOT / "compiler" / "src" / "compiler.c", *units, "-lm"])
        run([scope, "program.c"], expected="")
        run([tcc, "-std=c99", "-o", program, "program.c", "-lm"])
        run([program], expected="42")
        _, error = run([scope, "program.c", "missing"], status=1)
        if "could not resolve module 'b'" not in error:
            raise RuntimeError(f"Package-scope rejection diagnostic missing: {error}")
        print("PASS Linux compiler API generates and runs scoped program", flush=True)

        library_compiler = scratch / "library-compiler"
        library = scratch / "libexports.so"
        consumer = scratch / "c-consumer"
        run([tcc, "-std=c99", *flags, "-o", library_compiler,
             FIXTURES / "c_library_compiler_probe.c", ROOT / "compiler" / "src" / "compiler.c",
             *units, "-lm"])
        run([library_compiler, FIXTURES / "c_exports.vo4", scratch / "library.c",
             scratch / "generated.h", scratch / "declarations.c", scratch / "symbols.txt"])
        run([tcc, "-std=c99", "-shared", "-fPIC", "-DVO4_LIBRARY_RUNTIME",
             "-DVO4_RUNTIME_VALIDATE", "-o", library, scratch / "library.c", "-pthread", "-lm"])
        run([tcc, "-std=c99", "-I", scratch, "-o", consumer,
             FIXTURES / "c_export_link_consumer.c", library])
        library_env = dict(os.environ)
        library_env["LD_LIBRARY_PATH"] = os.pathsep.join(
            filter(None, (str(scratch), library_env.get("LD_LIBRARY_PATH"))))
        run([consumer], expected="", environment=library_env)
        run([tcc, "-std=c99", "-o", consumer, FIXTURES / "c_export_consumer.c", "-ldl"])
        run([consumer, library], expected="PASS C consumer: contexts, exports, exceptions and fatal cleanup")
        print("PASS generated C header and shared exports without main", flush=True)
        allocation = scratch / "c-export-allocation"
        run([tcc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", scratch, "-o", allocation,
             FIXTURES / "c_export_allocation_probe.c", "-pthread", "-lm"])
        run([allocation], expected="")
        print("PASS C string and buffer export allocation failures and cleanup", flush=True)

        tls_probe = scratch / "c-export-tls"
        tls_flags = (["-fsanitize=address,undefined", "-fno-omit-frame-pointer", "-no-pie"]
                     if args.asan else [])
        run([tcc, "-std=c99", *tls_flags, "-DVO4_RUNTIME_VALIDATE", "-I", scratch, "-o", tls_probe,
             FIXTURES / "c_export_tls_probe.c", "-pthread", "-lm"])
        _, error = run([tls_probe], expected="")
        if "VO4 runtime thread deactivation failed" not in error:
            raise RuntimeError(f"Thread deactivation failure was not reported: {error}")
        run([tls_probe, "key-failure"], expected="")
        print("PASS C library thread key and activation failures", flush=True)

        shutil.copyfile(FIXTURES / "compiler_cleanup_probe.h", scratch / "compiler_cleanup_probe.h")
        probes = {}
        for generic_contract in (False, True):
            probe = scratch / ("compiler-contract" if generic_contract else "compiler")
            defines = ["-DCOMPILER_PROBE"]
            if generic_contract:
                defines.append("-DGENERIC_CONTRACT_PROBE")
            run([tcc, "-std=c99", *defines, *flags, "-I", scratch, "-o", probe,
                 FIXTURES / "allocation_probe.c", *units, "-lm"])
            probes[generic_contract] = probe
        for index, group in enumerate(COMPILER_GROUPS):
            fixture_root = ROOT / "tests" / "runtime" / "weak_returns" if index == 4 else FIXTURES
            output, error = run([probes[index == 6], *(fixture_root / (name + ".vo4") for name in group)])
            if not output.startswith("PASS compiler arena cleanup after diagnostics and "):
                raise RuntimeError(f"Compiler cleanup group {group[0]} returned unexpected output: {output}{error}")
            print(output, flush=True)
            if index == 0:
                shutil.copyfile(scratch / "compiler-output.c", scratch / "program.c")
                runtime_probe = scratch / "runtime"
                run([tcc, "-std=c99", "-DVO4_RUNTIME_VALIDATE", "-I", scratch, "-o", runtime_probe,
                     FIXTURES / "allocation_probe.c", "-lm"])
                cases = json.loads((ROOT / "tests" / "harness" / "runtime_cases.json").read_text(encoding="utf-8"))
                expected = next(case["Output"] for case in cases if case["Name"] == group[0])
                run([runtime_probe], expected=expected)
                for failure in range(1, 65):
                    result = subprocess.run([str(runtime_probe), str(failure)], cwd=scratch,
                                            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                            encoding="utf-8", errors="replace")
                    if result.returncode == 0 and result.stdout.rstrip("\r\n") == expected:
                        if failure == 1:
                            raise RuntimeError("Runtime allocation sweep did not exercise a failure")
                        break
                    if (result.returncode != 1 or not re.search(
                            r"VO4 (object allocation|embedded object allocation|weak handle acquisition|"
                            r"string allocation|exception storage) failed", result.stderr)
                            or "allocation accounting mismatch" in result.stderr
                            or "live allocation at exit" in result.stderr):
                        raise RuntimeError(f"Runtime allocation failure {failure} was not cleaned up: "
                                           f"{result.stdout}{result.stderr}")
                else:
                    raise RuntimeError("Runtime allocation sweep exceeded its limit")
                print(f"PASS Linux runtime cleanup after {failure - 1} allocation failures", flush=True)
                for validation in (False, True):
                    context_probe = scratch / ("runtime-context-validate" if validation else "runtime-context")
                    defines = ["-DVO4_RUNTIME_VALIDATE"] if validation else []
                    run([tcc, "-std=c99", *defines, "-I", scratch, "-o", context_probe,
                         FIXTURES / "runtime_context_probe.c", "-lm"])
                    run([context_probe], expected="")
                print("PASS independent runtime state and cleanup with allocation failures", flush=True)
        run([probes[False], FIXTURES / "static_members.vo4",
             FIXTURES / "reject_static_virtual_method.vo4"])
        shutil.copyfile(scratch / "compiler-output.c", scratch / "program.c")
        for validation in (False, True):
            context_probe = scratch / ("static-context-validate" if validation else "static-context")
            defines = ["-DVO4_TEST_STATICS"]
            if validation:
                defines.append("-DVO4_RUNTIME_VALIDATE")
            run([tcc, "-std=c99", *defines, "-I", scratch, "-o", context_probe,
                 FIXTURES / "runtime_context_probe.c", "-lm"])
            run([context_probe], expected="")
        print("PASS independent class static state and cleanup", flush=True)
        for validation in (False, True):
            context_probe = scratch / ("fatal-context-validate" if validation else "fatal-context")
            defines = ["-DVO4_LIBRARY_RUNTIME", "-DVO4_TEST_FATAL"]
            if validation:
                defines.append("-DVO4_RUNTIME_VALIDATE")
            run([tcc, "-std=c99", *defines, "-I", scratch, "-o", context_probe,
                 FIXTURES / "runtime_context_probe.c", "-pthread", "-lm"])
            _, error = run([context_probe], expected="")
            if "VO4 object allocation failed" not in error:
                raise RuntimeError(f"Fatal context probe missed the allocation diagnostic: {error}")
        print("PASS fatal context cleanup and recovery boundary", flush=True)
        for validation in (False, True):
            context_probe = scratch / ("lifecycle-validate" if validation else "lifecycle")
            defines = ["-DVO4_LIBRARY_RUNTIME", "-DVO4_TEST_LIFECYCLE"]
            if validation:
                defines.append("-DVO4_RUNTIME_VALIDATE")
            run([tcc, "-std=c99", *defines, "-I", scratch, "-o", context_probe,
                 FIXTURES / "runtime_context_probe.c", "-lpthread", "-lm"])
            _, error = run([context_probe], expected="")
            if "VO4 object allocation failed" not in error:
                raise RuntimeError(f"Lifecycle probe missed the allocation diagnostic: {error}")
        print("PASS runtime context lifecycle, exclusion and fatal recovery", flush=True)
        for validation in (False, True):
            context_probe = scratch / ("parallel-context-validate" if validation else "parallel-context")
            defines = ["-DVO4_LIBRARY_RUNTIME"]
            if validation:
                defines.append("-DVO4_RUNTIME_VALIDATE")
            run([tcc, "-std=c99", *defines, "-I", scratch, "-o", context_probe,
                 FIXTURES / "runtime_context_threads_probe.c", "-lpthread", "-lm"])
            run([context_probe], expected="")
        print("PASS parallel independent runtime contexts", flush=True)


if __name__ == "__main__":
    main()
