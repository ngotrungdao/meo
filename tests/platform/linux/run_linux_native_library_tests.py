#!/usr/bin/env python3
"""Verify Linux native library inspection, static linking, and cleanup."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import os
import shutil
import subprocess
import tempfile

ROOT = TESTS.parent


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--clang", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--asan", action="store_true", help="Build the link failure probe with AddressSanitizer")
    args = parser.parse_args()
    compiler, clang, cc = args.compiler.resolve(), args.clang.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-linux-native-libraries-") as directory:
        root = Path(directory)
        tmp = root / "temp"
        tmp.mkdir()
        env = dict(os.environ, MEO_CLANG=str(clang), TMPDIR=str(tmp))
        source, header, output = root / "main.meo", root / "api.h", root / "main.c"
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")

        def run(*command, status=0, contains=None, environment=env):
            result = subprocess.run([str(x) for x in command], cwd=root, env=environment,
                                    capture_output=True, text=True, timeout=60)
            combined = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in combined) or "LeakSanitizer" in combined:
                raise RuntimeError(f"{command}: exit {result.returncode}\n{combined}")
            if list(tmp.iterdir()):
                raise RuntimeError(f"Native validation left temporary files: {list(tmp.iterdir())}")
            return result

        def make_archive(name, code):
            c, obj, archive = root / f"{name}.c", root / f"{name}.o", root / f"{name}.a"
            c.write_text(code, encoding="utf-8")
            run(cc, "-std=c99", "-c", "-o", obj, c)
            run("ar", "rcs", archive, obj)
            return archive

        driver = ROOT / "driver"
        toolchain_probe = root / "toolchain-probe"
        run(cc, "-std=c99", "-I", driver, "-o", toolchain_probe,
            ROOT / "tests" / "platform/linux/providers/linux_toolchain_probe.c", driver / "toolchain" / "clang_linux.c")
        run(toolchain_probe)
        witness_probe = root / "witness-probe"
        run(cc, "-std=c99", "-I", driver, "-o", witness_probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_witness_probe.c",
            driver / "native" / "elf64" / "native_linux_origin.c")
        run(witness_probe)

        good = make_archive("good", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n")
        weak = make_archive("weak", "#include <stdint.h>\n__attribute__((weak)) int64_t add(int64_t a, int64_t b) { return a+b; }\n")
        absent = make_archive("absent", "int other(void) { return 1; }\n")
        variable = make_archive("variable", "int add = 1;\n")
        shared = root / "libsnapshot.so"
        run(cc, "-shared", "-Wl,-soname=libsnapshot.so", "-o", shared, root / "good.c")
        base = [compiler, "--emit-c", "--c-header", header, source, output]

        def fail(expected, *libraries):
            output.write_text("preserved", encoding="utf-8")
            flags = [value for path in libraries for value in ("--native-lib", path)]
            run(*base, *flags, status=1, contains=expected)
            if output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("Failed provider inspection modified generated output")

        run(*base)
        run(*base, "--native-lib", good)
        run(*base, "--native-lib", weak)
        backend_dir = root / "backend-path"
        backend_dir.mkdir()
        (backend_dir / "clang").symlink_to(clang)
        fallback_env = dict(env, PATH=str(backend_dir) + os.pathsep + env.get("PATH", ""))
        for value in (None, ""):
            if value is None:
                fallback_env.pop("MEO_CLANG", None)
            else:
                fallback_env["MEO_CLANG"] = value
            run(compiler, "--c-header", header, "--native-lib", good, source, environment=fallback_env)
            if run(root / "main").stdout != "3\n":
                raise RuntimeError("Native build using backend PATH fallback produced incorrect output")
        probe = root / "library-allocation-probe"
        flags = ["-fsanitize=address", "-fno-omit-frame-pointer", "-no-pie"] if args.asan else []
        run(cc, "-std=c99", *flags, "-I", ROOT / "driver", "-o", probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_library_probe.c",
            ROOT / "driver" / "target" / "linux.c",
            ROOT / "driver" / "native" / "elf64" / "native_linux_origin.c",
            ROOT / "driver" / "native" / "elf64" / "native_header_object.c")
        succeeded, export_attempts = map(int, run(probe, "--exports", 0).stdout.split())
        if not succeeded or not export_attempts:
            raise RuntimeError("Library export parser allocation probe did not exercise success")
        for failure in range(1, export_attempts + 1):
            if int(run(probe, "--exports", failure).stdout.split()[0]):
                raise RuntimeError(f"Library export parser allocation failure {failure} was not propagated")
        succeeded, attempts = map(int, run(probe, good, 0, "none").stdout.split())
        if not succeeded or not attempts:
            raise RuntimeError("Library allocation probe did not exercise a successful validation")
        for failure in range(1, attempts + 1):
            succeeded, _ = map(int, run(probe, good, failure, "none").stdout.split())
            if succeeded:
                raise RuntimeError(f"Library allocation failure {failure} was not propagated")
        for failure in ("open", "fstat", "read", "eof", "close"):
            succeeded, _ = map(int, run(probe, good, 0, failure).stdout.split())
            if succeeded:
                raise RuntimeError(f"Library {failure} failure was not propagated")
        combined = run(probe, good, 0, "fstat-close")
        if (int(combined.stdout.split()[0]) or "could not inspect native library" not in combined.stderr or
                "could not close native library" not in combined.stderr):
            raise RuntimeError("Combined inspection and close failures were not reported")
        for behavior in ("eintr", "short"):
            if not int(run(probe, good, 0, behavior).stdout.split()[0]):
                raise RuntimeError(f"Native library read did not handle {behavior}")
        staged, stage_attempts = map(int, run(probe, good, 0, "none", "stage", absent).stdout.split())
        if not staged or stage_attempts <= attempts:
            raise RuntimeError("Snapshot allocation probe did not exercise staging")
        for failure in range(1, stage_attempts + 1):
            staged, _ = map(int, run(probe, good, failure, "none", "stage", absent).stdout.split())
            if staged:
                raise RuntimeError(f"Snapshot allocation failure {failure} was not propagated")
        shared_staged, shared_attempts = map(int, run(probe, shared, 0, "none", "stage", absent).stdout.split())
        if not shared_staged or not shared_attempts:
            raise RuntimeError("Shared snapshot staging probe did not exercise validation")
        for failure in range(1, shared_attempts + 1):
            if int(run(probe, shared, failure, "none", "stage", absent).stdout.split()[0]):
                raise RuntimeError(f"Shared snapshot allocation failure {failure} was not propagated")
        for failure in ("memfd", "write", "seal", "snapshot-stat", "pread",
                        "corrupt-before-seal", "extend-before-seal", "snapshot-close"):
            if int(run(probe, shared, 0, failure, "stage").stdout.split()[0]):
                raise RuntimeError(f"Shared snapshot {failure} failure was not propagated")
        for failure in ("second-write", "first-snapshot-close"):
            if int(run(probe, shared, 0, failure, "stage", absent).stdout.split()[0]):
                raise RuntimeError(f"Mixed snapshot {failure} failure was not propagated")
        marker, constructor_source, constructor_library = root / "loaded", root / "load.c", root / "load.so"
        constructor_source.write_text("#include <stdint.h>\n#include <stdio.h>\n"
                                      f'__attribute__((constructor)) static void init(void) {{ FILE *f = fopen("{marker}", "w"); '
                                      "if (f) fclose(f); }\n"
                                      "int64_t add(int64_t a, int64_t b) { return a+b; }\n",
                                      encoding="utf-8")
        run(cc, "-shared", "-o", constructor_library, constructor_source)
        if not int(run(probe, constructor_library, 0, "none", "stage").stdout.split()[0]) or marker.exists():
            raise RuntimeError("Shared snapshot staging executed a library constructor")
        for failure in ("memfd", "write", "zero-write", "seal", "seek", "snapshot-stat", "pread", "pread-eof",
                        "corrupt-before-seal", "extend-before-seal", "snapshot-close"):
            staged, _ = map(int, run(probe, good, 0, failure, "stage").stdout.split())
            if staged:
                raise RuntimeError(f"Snapshot {failure} failure was not propagated")
        for failure in ("second-write", "first-snapshot-close", "child-fcntl-get",
                        "child-fcntl-set", "child-fcntl-set-second"):
            if int(run(probe, good, 0, failure, "stage", absent).stdout.split()[0]):
                raise RuntimeError(f"Snapshot {failure} failure was not propagated")
        for behavior in ("child-fcntl-get-eintr", "child-fcntl-set-eintr"):
            if not int(run(probe, good, 0, behavior, "stage", absent).stdout.split()[0]):
                raise RuntimeError(f"Snapshot child preparation did not handle {behavior}")
        combined = run(probe, good, 0, "seal-close", "stage")
        if (int(combined.stdout.split()[0]) or "could not seal native library snapshot" not in combined.stderr or
                "could not close native library snapshot" not in combined.stderr):
            raise RuntimeError("Combined snapshot seal and close failures were not reported")
        for behavior in ("write-eintr", "write-short", "pread-eintr", "pread-short"):
            if not int(run(probe, good, 0, behavior, "stage").stdout.split()[0]):
                raise RuntimeError(f"Native library staging did not handle {behavior}")
        for behavior, expected in (("none", 1), ("dupfd", 0)):
            result = subprocess.run([str(probe), str(good), "0", behavior, "stage", str(good), "close-stdin"], cwd=root,
                                    env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True,
                                    timeout=60)
            if result.returncode or int(result.stdout.split()[0]) != expected or list(tmp.iterdir()):
                raise RuntimeError(f"Snapshot descriptor handling failed for {behavior}: {result.stderr}")
        snapshot_probe = root / "snapshot-probe"
        driver = ROOT / "driver"
        run(cc, "-std=c99", "-I", driver, "-o", snapshot_probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_snapshot_probe.c",
            driver / "host" / "linux" / "native_linux_libraries.c",
            driver / "native" / "elf64" / "native_linux_shared.c",
            driver / "common" / "native_symbols.c", driver / "native" / "archive" / "native_archive.c",
            driver / "native" / "elf64" / "native_elf_object.c", driver / "target" / "linux.c",
            driver / "native" / "elf64" / "native_linux_origin.c",
            driver / "native" / "elf64" / "native_header_object.c")
        caller, linked = root / "snapshot-caller.c", root / "snapshot-linked"
        caller.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\nint other(void);\n"
                          "int main(void) { return add(21, 21) != 42 || other() != 1; }\n",
                          encoding="utf-8")
        probe_link = subprocess.run([str(cc), "-std=c99", "-o", str(linked), str(caller),
                                     "-x", "binary", str(good), str(absent), "-x", "none", "-lm"],
                                    cwd=root, env=env, capture_output=True, text=True, timeout=60)
        mode = "binary" if probe_link.returncode == 0 else "auto"
        if mode == "auto":
            run(cc, "-std=c99", "-o", linked, caller, good, absent, "-lm")
        run(linked)
        linked.unlink()

        def link_snapshots(name, first, symbol, shared_library=False):
            snapshot_input, snapshot_alias = root / f"{name}.a", root / f"{name}-alias.a"
            baseline, second_input = root / f"{name}-baseline.a", root / f"{name}-second.a"
            second_baseline = root / f"{name}-second-baseline.a"
            snapshot_input.write_bytes(first.read_bytes())
            os.link(snapshot_input, snapshot_alias)
            baseline.write_bytes(first.read_bytes())
            second_input.write_bytes(absent.read_bytes())
            second_baseline.write_bytes(absent.read_bytes())
            extra = ["shared"] if shared_library else []
            run(snapshot_probe, snapshot_input, snapshot_alias, baseline, second_input, second_baseline,
                cc, caller, linked, mode, symbol, *extra)
            if shared_library:
                dynamic = run("readelf", "-d", linked).stdout
                needed = [line for line in dynamic.splitlines() if "(NEEDED)" in line]
                if not any("[libsnapshot.so]" in line for line in needed) or any(
                        "/proc/self/fd/" in line for line in needed):
                    raise RuntimeError("Shared snapshot did not produce a deployable SONAME dependency")
            run(linked, environment=dict(env, LD_LIBRARY_PATH=str(root)) if shared_library else env)
            linked.unlink()

        link_snapshots("snapshot", good, "add 2 1")
        link_snapshots("shared-snapshot", shared, "add 2 1", shared_library=True)
        weak_math = make_archive("weak_math", "__attribute__((weak)) double cos(double x) "
                                 "{ (void)x; return 73.0; }\n")
        caller.write_text("#include <math.h>\nint other(void);\n"
                          "int main(void) { volatile double x = 0.25; "
                          "return cos(x) != 73.0 || other() != 1; }\n", encoding="utf-8")
        link_snapshots("snapshot-math", weak_math, "cos 1 1")
        link_probe = root / "link-probe"
        run(cc, "-std=c99", "-I", driver, "-o", link_probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_link_probe.c",
            driver / "host" / "linux" / "native_linux_link.c",
            driver / "native" / "elf64" / "native_linux_origin.c",
            driver / "host" / "linux" / "native_linux_libraries.c",
            driver / "native" / "elf64" / "native_linux_shared.c",
            driver / "common" / "native_symbols.c", driver / "native" / "archive" / "native_archive.c",
            driver / "native" / "elf64" / "native_elf_object.c",
            driver / "toolchain" / "clang_linux.c", driver / "target" / "linux.c",
            driver / "native" / "elf64" / "native_header_object.c")
        caller.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n"
                          "int main(void) { return add(21, 21) != 42; }\n", encoding="utf-8")
        failure_probe = root / "link-failure-probe"
        run(cc, "-std=c99", *flags, "-I", driver, "-o", failure_probe,
            ROOT / "tests" / "platform/linux/providers/linux_native_link_failure_probe.c",
            driver / "native" / "elf64" / "native_linux_origin.c",
            driver / "host" / "linux" / "native_linux_libraries.c",
            driver / "native" / "elf64" / "native_linux_shared.c",
            driver / "common" / "native_symbols.c", driver / "native" / "archive" / "native_archive.c",
            driver / "native" / "elf64" / "native_elf_object.c",
            driver / "toolchain" / "clang_linux.c", driver / "target" / "linux.c",
            driver / "native" / "elf64" / "native_header_object.c")
        counts = list(map(int, run(failure_probe, caller, good, linked, "none", 0).stdout.split()))
        if counts[0] != 1 or len(counts) != 7 or not all(counts[1:]):
            raise RuntimeError(f"Native link failure probe did not exercise its paths: {counts}")
        for kind, count in zip(("allocation", "open", "close", "read", "fork", "wait"), counts[1:]):
            for attempt in range(1, count + 1):
                result = run(failure_probe, caller, good, linked, kind, attempt)
                if int(result.stdout.split()[0]):
                    raise RuntimeError(f"Native link {kind} failure {attempt} was not propagated")
                if not result.stderr:
                    raise RuntimeError(f"Native link {kind} failure {attempt} was not reported")
        for kind in ("missing-mark", "missing-providers", "missing-dependencies", "missing-assembly",
                     "mark", "providers", "dependencies", "anchor", "witness"):
            result = run(failure_probe, caller, good, linked, kind, 0)
            if int(result.stdout.split()[0]) or not result.stderr:
                raise RuntimeError(f"Native target {kind} failure was not reported")
            if list(tmp.iterdir()):
                raise RuntimeError(f"Native target {kind} failure left temporary files")
        counts = list(map(int, run(failure_probe, caller, good, linked, "none", 0, "library").stdout.split()))
        if counts[0] != 1 or len(counts) != 7 or not all(counts[1:]):
            raise RuntimeError(f"Native library link failure probe did not exercise its paths: {counts}")
        for kind, count in zip(("allocation", "open", "close", "read", "fork", "wait"), counts[1:]):
            for attempt in range(1, count + 1):
                result = run(failure_probe, caller, good, linked, kind, attempt, "library")
                if int(result.stdout.split()[0]) or not result.stderr:
                    raise RuntimeError(f"Native library link {kind} failure {attempt} was not propagated")
        for kind in ("missing-mark", "missing-providers", "missing-dependencies", "missing-assembly",
                     "mark", "providers", "dependencies", "anchor", "witness"):
            result = run(failure_probe, caller, good, linked, kind, 0, "library")
            if int(result.stdout.split()[0]) or not result.stderr:
                raise RuntimeError(f"Native library target {kind} failure was not reported")
        run(link_probe, caller, good, linked, "add")
        run(linked)
        shared_env = dict(env, LD_LIBRARY_PATH=str(root), LD_PRELOAD="")
        run(link_probe, caller, shared, linked, "add")
        run(linked, environment=shared_env)
        caller.write_text("#include <math.h>\nint main(void) { volatile double x = 0.25; "
                          "return cos(x) != 73.0; }\n", encoding="utf-8")
        run(link_probe, caller, weak_math, linked, "cos")
        run(linked)
        start = make_archive("start", "__attribute__((weak)) void _start(void) {}\n")
        caller.write_text("extern void _start(void);\n"
                          "int main(void) { void (*volatile f)(void) = _start; return f == 0; }\n",
                          encoding="utf-8")
        run(link_probe, caller, start, linked, "_start", status=1,
            contains="could not verify native symbol providers")
        executable = root / "main"
        executable.write_bytes(b"preserved")
        run(compiler, "--c-header", header, "--native-lib", good, source)
        if run(executable).stdout.strip() != "3":
            raise RuntimeError("Native executable did not use the supplied provider")
        run(compiler, "--c-header", header, "--native-lib", weak, source)
        if run(executable).stdout.strip() != "3":
            raise RuntimeError("Native executable did not use the weak supplied provider")
        constructor = make_archive("constructor", "#include <stdint.h>\nstatic int bias;\n"
                                   "__attribute__((constructor)) static void init(void) { bias = 10; }\n"
                                   "int64_t add(int64_t a, int64_t b) { return a + b + bias; }\n")
        run(compiler, "--c-header", header, "--native-lib", constructor, source)
        if run(executable).stdout.strip() != "13":
            raise RuntimeError("Native provider constructor did not run")
        source.write_text('import std.console { print }; extern "C" float64 cos(float64 xValue); '
                          'void main() { unsafe { print(cos(0.25)); } }', encoding="utf-8")
        header.write_text("#include <math.h>\n", encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", weak_math, source)
        if float(run(executable).stdout.strip()) != 73.0:
            raise RuntimeError("C backend substituted a builtin for the supplied provider")
        builtin = make_archive("builtin", "double native_cos(double x) __asm__(\"__builtin_cos\");\n"
                               "double native_cos(double x) { (void)x; return 74.0; }\n")
        source.write_text('import std.console { print }; extern "C" float64 __builtin_cos(float64 xValue); '
                          'void main() { unsafe { print(__builtin_cos(0.25)); } }', encoding="utf-8")
        header.write_text("double __builtin_cos(double);\n", encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", builtin, source)
        if float(run(executable).stdout.strip()) != 74.0:
            raise RuntimeError("C backend substituted an explicitly named builtin")
        for declaration in ("#define __builtin_cos(x) (x)\n",
                            "static inline double __builtin_cos(double x) { return x; }\n"):
            header.write_text(declaration, encoding="utf-8")
            run(compiler, "--c-header", header, "--native-lib", builtin, source, status=1,
                contains="C header")
        builtin_sin = make_archive("builtin_sin", "double native_sin(double x) __asm__(\"__builtin_sin\");\n"
                                   "double native_sin(double x) { (void)x; return 75.0; }\n")
        source.write_text('import std.console { print }; extern "C" float64 __builtin_cos(float64 xValue); '
                          'extern "C" float64 __builtin_sin(float64 xValue); '
                          'void main() { unsafe { print(__builtin_cos(0.25)); '
                          'print(__builtin_sin(0.5)); } }', encoding="utf-8")
        header.write_text("double __builtin_cos(double);\ndouble __builtin_sin(double);\n", encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", builtin, "--native-lib", builtin_sin, source)
        if [float(value) for value in run(executable).stdout.splitlines()] != [74.0, 75.0]:
            raise RuntimeError("Multiple explicitly named builtins did not use their supplied providers")
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")
        executable.write_bytes(b"preserved")
        run(compiler, "--c-header", header, "--native-lib", absent, source, status=1,
            contains="no explicitly supplied native library provides")
        if executable.read_bytes() != b"preserved":
            raise RuntimeError("Provider validation failure modified an existing executable")
        fail_backend = root / "fail-linker"
        fail_backend.write_text("#!/bin/sh\nfor arg in \"$@\"; do\n"
                                "  if [ \"$arg\" = -r ]; then echo forced-link-failure >&2; exit 1; fi\n"
                                "done\nexec \"$MEO_REAL_BACKEND\" \"$@\"\n", encoding="utf-8")
        fail_backend.chmod(0o700)
        failing_env = dict(env, MEO_CLANG=str(fail_backend), MEO_REAL_BACKEND=str(clang))
        run(compiler, "--c-header", header, "--native-lib", good, source, status=1,
            contains="forced-link-failure", environment=failing_env)
        if executable.read_bytes() != b"preserved":
            raise RuntimeError("Backend failure modified an existing executable")
        mutation = root / "mutate-needed.py"
        mutation.write_text(
            "from pathlib import Path\nimport sys\n"
            "path = Path(sys.argv[1])\ndata = path.read_bytes()\n"
            "old = b'libc.so.6\\0'\nnew = b'/dev/fd/7\\0'\n"
            "if old not in data: sys.exit('missing libc dependency')\n"
            "path.write_bytes(data.replace(old, new))\n",
            encoding="utf-8")
        corrupt_backend = root / "corrupt-dependency"
        corrupt_backend.write_text(
            "#!/bin/sh\n"
            "previous=; output=; final=\n"
            "for arg in \"$@\"; do\n"
            "  if [ \"$previous\" = -o ]; then output=$arg; fi\n"
            "  if [ \"$arg\" = -lm ]; then final=yes; fi\n"
            "  previous=$arg\n"
            "done\n"
            "\"$MEO_REAL_BACKEND\" \"$@\" || exit $?\n"
            "if [ \"$final\" = yes ]; then python3 \"$MEO_MUTATE_SCRIPT\" \"$output\"; fi\n",
            encoding="utf-8")
        corrupt_backend.chmod(0o700)
        corrupt_env = dict(env, MEO_CLANG=str(corrupt_backend), MEO_REAL_BACKEND=str(clang),
                           MEO_MUTATE_SCRIPT=str(mutation))
        run(compiler, "--c-header", header, "--native-lib", good, source, status=1,
            contains="could not verify native executable dependencies", environment=corrupt_env)
        if executable.read_bytes() != b"preserved":
            raise RuntimeError("Dependency verification failure modified an existing executable")
        source.write_text('extern "C" void _start(); void main() { unsafe { _start(); } }',
                          encoding="utf-8")
        header.write_text("void _start(void);\n", encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", start, source, status=1,
            contains="could not verify native symbol providers")
        if executable.read_bytes() != b"preserved":
            raise RuntimeError("Provider collision modified an existing executable")
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")
        hardlink = root / "same.a"
        os.link(good, hardlink)
        run(*base, "--native-lib", good, "--native-lib", good, "--native-lib", hardlink)
        run(compiler, "--c-header", header, "--native-lib", good, "--native-lib", hardlink, source)
        if run(executable).stdout.strip() != "3":
            raise RuntimeError("Hard-linked native inputs were not deduplicated")
        fail("multiple explicitly supplied native libraries provide", good, weak)
        fail("no explicitly supplied native library provides", absent)
        fail("not a function definition", variable)
        fail("could not open native library", root / "missing.a")
        fail("malformed, unsupported", root / "good.o")
        fail("could not inspect native library", root)
        fifo = root / "fifo"
        os.mkfifo(fifo)
        fail("could not inspect native library", fifo)
        corrupt = root / "corrupt.a"
        data = good.read_bytes()
        corrupt.write_bytes(data[:-1])
        fail("malformed, unsupported", corrupt)
        run(*base, "--native-lib", shared)
        shared_alias = root / "provider-alias.so"
        os.link(shared, shared_alias)
        run(*base, "--native-lib", shared, "--native-lib", shared_alias)
        fail("multiple explicitly supplied native libraries provide", shared, good)
        shared_missing = root / "missing-provider.so"
        run(cc, "-shared", "-o", shared_missing, root / "absent.c")
        fail("no explicitly supplied native library provides", shared_missing)
        shared_variable = root / "variable-provider.so"
        run(cc, "-shared", "-o", shared_variable, root / "variable.c")
        fail("not a function definition", shared_variable)
        run(compiler, "--c-header", header, "--native-lib", shared, source)
        if run(executable, environment=shared_env).stdout.strip() != "3":
            raise RuntimeError("Shared native provider was not called")
        dependencies = run("readelf", "-d", executable).stdout
        if "[libsnapshot.so]" not in dependencies or "/proc/self/fd/" in dependencies:
            raise RuntimeError("Shared native executable has an invalid dependency")
        override_source = root / "override.c"
        override_source.write_text("#include <stdint.h>\nint64_t add(int64_t a, int64_t b) "
                                   "{ (void)a; (void)b; return 99; }\n"
                                   "int64_t sub(int64_t a, int64_t b) "
                                   "{ (void)a; (void)b; return 88; }\n", encoding="utf-8")
        override = root / "override.so"
        run(cc, "-shared", "-o", override, override_source)
        if run(executable, environment=dict(shared_env, LD_PRELOAD=str(override))).stdout.strip() != "99":
            raise RuntimeError("Shared provider did not follow Linux interposition semantics")
        missing_env = dict(env, LD_LIBRARY_PATH=str(root / "missing-directory"), LD_PRELOAD="")
        missing = subprocess.run([str(executable)], cwd=root, env=missing_env,
                                 capture_output=True, text=True, timeout=30)
        if missing.returncode == 0 or "libsnapshot.so" not in missing.stderr:
            raise RuntimeError("Missing runtime shared library was not reported by the loader")
        run(compiler, "--c-header", header, "--native-lib", constructor_library, source)
        if marker.exists():
            raise RuntimeError("Shared constructor ran during executable build")
        if run(executable, environment=shared_env).stdout.strip() != "3" or not marker.exists():
            raise RuntimeError("Shared constructor did not run at executable startup")
        no_soname = root / "no-soname.so"
        run(cc, "-shared", "-o", no_soname, root / "good.c")
        run(compiler, "--c-header", header, "--native-lib", no_soname, source)
        if run(executable, environment=shared_env).stdout.strip() != "3":
            raise RuntimeError("Unnamed shared native provider was not called")
        dependencies = run("readelf", "-d", executable).stdout
        if "[no-soname.so]" not in dependencies or "/proc/self/fd/" in dependencies:
            raise RuntimeError("Unnamed shared native executable has an invalid dependency")
        unusual = root / "-name space.so"
        unusual.write_bytes(no_soname.read_bytes())
        run(compiler, "--c-header", header, "--native-lib", unusual, source)
        if run(executable, environment=shared_env).stdout.strip() != "3":
            raise RuntimeError("Unnamed shared provider with an unusual filename was not called")
        unnamed_staged, unnamed_attempts = map(int, run(probe, no_soname, 0, "none", "stage").stdout.split())
        if not unnamed_staged:
            raise RuntimeError("Unnamed shared snapshot staging failed")
        for failure in range(1, unnamed_attempts + 1):
            if int(run(probe, no_soname, failure, "none", "stage").stdout.split()[0]):
                raise RuntimeError(f"Unnamed snapshot allocation failure {failure} was not propagated")
        caller.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n"
                          "int main(void) { return add(21, 21) != 42; }\n", encoding="utf-8")
        changed_library = root / "changed.so"
        changed_library.write_bytes(no_soname.read_bytes())
        run(link_probe, caller, changed_library, linked, "add", "--mutate")
        if changed_library.read_bytes() != b"changed":
            raise RuntimeError("Unnamed provider mutation was not exercised")
        changed_library.write_bytes(no_soname.read_bytes())
        run(linked, environment=shared_env)
        shared_counts = list(map(int, run(failure_probe, caller, no_soname, linked, "none", 0).stdout.split()))
        if shared_counts[0] != 1 or len(shared_counts) != 7:
            raise RuntimeError(f"Unnamed shared link probe failed: {shared_counts}")
        for kind, count in zip(("allocation", "open", "close", "read", "fork", "wait"), shared_counts[1:]):
            for attempt in range(1, count + 1):
                result = run(failure_probe, caller, no_soname, linked, kind, attempt)
                if int(result.stdout.split()[0]) or not result.stderr:
                    raise RuntimeError(f"Unnamed shared link {kind} failure {attempt} was not propagated")
        for kind in ("mkdir", "symlink", "unlink-shared", "rmdir-shared"):
            result = run(failure_probe, caller, no_soname, linked, kind, 1)
            if int(result.stdout.split()[0]) or not result.stderr:
                raise RuntimeError(f"Unnamed shared link {kind} failure was not propagated")
        gcc = shutil.which("gcc")
        if gcc:
            advanced = root / "advanced.c"
            advanced_library = root / "libadvanced.so"
            advanced.write_text("static long impl(long a,long b) { return a+b+3; }\n"
                                "static void *resolve(void) { return impl; }\n"
                                'long add(long,long) __attribute__((ifunc("resolve")));\n',
                                encoding="utf-8")
            run(gcc, "-shared", "-fPIC", "-Wl,-soname=libadvanced.so",
                "-o", advanced_library, advanced)
            run(compiler, "--c-header", header, "--native-lib", advanced_library, source)
            if run(executable, environment=shared_env).stdout.strip() != "6":
                raise RuntimeError("Shared indirect-function provider was not called")
            versions = root / "versions.map"
            versions.write_text("OLD {};\nNEW {} OLD;\n", encoding="utf-8")
            advanced.write_text("long old_add(long a,long b) { return a+b+100; }\n"
                                "long new_add(long a,long b) { return a+b+10; }\n"
                                '__asm__(".symver old_add,add@OLD");\n'
                                '__asm__(".symver new_add,add@@NEW");\n', encoding="utf-8")
            run(gcc, "-shared", "-fPIC", "-Wl,-soname=libadvanced.so",
                f"-Wl,--version-script={versions}", "-o", advanced_library, advanced)
            run(compiler, "--c-header", header, "--native-lib", advanced_library, source)
            if run(executable, environment=shared_env).stdout.strip() != "13":
                raise RuntimeError("Shared default-version provider was not called")
        needs_helper = make_archive("needs_helper", "#include <stdint.h>\nint64_t helper(void);\n"
                                    "int64_t add(int64_t a,int64_t b) { return a+b+helper(); }\n")
        helper_source = root / "helper.c"
        helper_source.write_text("#include <stdint.h>\nint64_t helper(void) { return 5; }\n",
                                 encoding="utf-8")
        helper_library = root / "helper.so"
        run(cc, "-shared", "-o", helper_library, helper_source)
        for libraries in ((needs_helper, helper_library), (helper_library, needs_helper)):
            run(compiler, "--c-header", header, "--native-lib", libraries[0],
                "--native-lib", libraries[1], source)
            if run(executable, environment=shared_env).stdout.strip() != "8":
                raise RuntimeError("Static provider could not use a shared dependency")
        subtract = make_archive("subtract", "#include <stdint.h>\nint64_t sub(int64_t a, int64_t b) { return a-b; }\n")
        source.write_text('extern "C" int64 add(int64 aValue, int64 bValue); '
                          'extern "C" int64 sub(int64 aValue, int64 bValue); void main() {}', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n"
                          "int64_t sub(int64_t, int64_t);\n", encoding="utf-8")
        run(*base, "--native-lib", good, "--native-lib", subtract)
        fail("no explicitly supplied native library provides 'sub'", good)
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'extern "C" int64 sub(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); print(sub(1, 2)); } }',
                          encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", good, "--native-lib", subtract, source)
        if run(executable).stdout.splitlines() != ["3", "-1"]:
            raise RuntimeError("Multiple native providers were not linked correctly")
        for libraries in ((shared, subtract), (subtract, shared)):
            run(compiler, "--c-header", header, "--native-lib", libraries[0],
                "--native-lib", libraries[1], source)
            if run(executable, environment=shared_env).stdout.splitlines() != ["3", "-1"]:
                raise RuntimeError("Mixed shared and static native providers were not linked correctly")
            if run(executable, environment=dict(shared_env, LD_PRELOAD=str(override))).stdout.splitlines() != ["99", "-1"]:
                raise RuntimeError("Shared interposition changed a verified static provider")
        shared_sub = root / "shared-sub.so"
        run(cc, "-shared", "-o", shared_sub, root / "subtract.c")
        for libraries in ((shared, shared_sub), (shared_sub, shared)):
            run(compiler, "--c-header", header, "--native-lib", libraries[0],
                "--native-lib", libraries[1], source)
            if run(executable, environment=shared_env).stdout.splitlines() != ["3", "-1"]:
                raise RuntimeError("Multiple shared providers were not linked correctly")
        colliding_add = root / "collision-add.so"
        colliding_sub = root / "collision-sub.so"
        run(cc, "-shared", "-Wl,-soname=collision.so", "-o", colliding_add, root / "good.c")
        run(cc, "-shared", "-Wl,-soname=collision.so", "-o", colliding_sub, root / "subtract.c")
        previous_executable = executable.read_bytes()
        run(compiler, "--c-header", header, "--native-lib", colliding_add,
            "--native-lib", colliding_sub, source, status=1, contains="dependency name 'collision.so'")
        if executable.read_bytes() != previous_executable:
            raise RuntimeError("Colliding shared dependencies modified the executable")
        first_dir, second_dir = root / "first", root / "second"
        first_dir.mkdir()
        second_dir.mkdir()
        run(cc, "-shared", "-o", first_dir / "same.so", root / "good.c")
        run(cc, "-shared", "-o", second_dir / "same.so", root / "subtract.c")
        run(compiler, "--c-header", header, "--native-lib", first_dir / "same.so",
            "--native-lib", second_dir / "same.so", source, status=1,
            contains="dependency name 'same.so'")
        if executable.read_bytes() != previous_executable:
            raise RuntimeError("Colliding unnamed dependencies modified the executable")
        shared_builtin = root / "libbuiltin.so"
        run(cc, "-shared", "-Wl,-soname=libbuiltin.so", "-o", shared_builtin, root / "builtin.c")
        source.write_text('import std.console { print }; extern "C" float64 __builtin_cos(float64 xValue); '
                          'void main() { unsafe { print(__builtin_cos(0.25)); } }', encoding="utf-8")
        header.write_text("double __builtin_cos(double);\n", encoding="utf-8")
        run(compiler, "--c-header", header, "--native-lib", shared_builtin, source)
        if float(run(executable, environment=shared_env).stdout.strip()) != 74.0:
            raise RuntimeError("Shared explicitly named builtin did not use its provider")
        source.write_text("void main() {}", encoding="utf-8")
        run(compiler, "--emit-c", "--native-lib", good, source, output)
        fail("malformed, unsupported", corrupt)
        print(f"PASS Linux native library inspection and {attempts + stage_attempts} allocation failures")


if __name__ == "__main__":
    main()
