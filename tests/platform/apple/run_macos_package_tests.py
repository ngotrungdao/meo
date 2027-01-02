#!/usr/bin/env python3
"""Verify macOS package builds, standalone libraries, and native dependencies."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import fcntl
import inspect
import os
import re
import subprocess
import sys
import tempfile

ROOT = TESTS.parent

from tests.interop.abi.abi_v2_tests import (BASELINE, check_versions, compile_clients,
                          exercise_additive_binary_upgrade, run_clients)


def dylib_exports(path):
    result = subprocess.run(["nm", "-gjU", str(path)], check=True, capture_output=True,
                            text=True, timeout=30)
    return {name[1:] if name.startswith("_") else name
            for name in result.stdout.splitlines()}


def check_sdk_projections(root, clang):
    sdk = subprocess.check_output(["/usr/bin/xcrun", "--show-sdk-path"], text=True, timeout=30).strip()
    for name in ("macos_system_projection_probe", "macos_framework_projection_probe"):
        probe = root / name
        subprocess.run([clang, "-std=c99", "-Wall", "-Wextra", "-Werror",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        TESTS / "platform/apple/providers" / f"{name}.c", "-o", probe], check=True, timeout=60)
        result = subprocess.run([probe, sdk], cwd=root, capture_output=True, text=True, timeout=60)
        if result.returncode or "AddressSanitizer" in result.stderr or "runtime error:" in result.stderr:
            raise RuntimeError(f"{name} failed\n{result.stdout}{result.stderr}")
        if name == "macos_framework_projection_probe":
            for marker in ("widget/meo.toml:15:", "Left.framework/Left.tbd", "SDK 'sdk'",
                           "no compatible arm64 macOS target", "invalid or unsupported TAPI v4 metadata",
                           "invalid or cyclic SDK reexport", "missing embedded framework library",
                           "Missing.framework/Versions/A/Missing required by ",
                           "Left.framework/Versions/A/Left required by "):
                if marker not in result.stderr:
                    raise RuntimeError(f"missing SDK diagnostic {marker!r}")
        print(result.stdout.strip(), flush=True)


def build_driver_probe(root, clang):
    # Use the same source list and installation steps as the production driver.
    # Replace just the units compiled into the fault-injection fixture.
    fixture = ROOT / "tests/tooling/cli/providers/macos_driver_allocation_probe.c"
    units = re.findall(r'^#include "([^"]+\.c)"', fixture.read_text(encoding="utf-8"), re.M)
    original, *included = [str((fixture.parent / source).resolve()) for source in units]
    wrapper = root / "clang-probe"
    wrapper.write_text(
        f"#!{sys.executable}\n"
        "import os, sys\n"
        f"original = {original!r}\n"
        f"replacement = {str(fixture)!r}\n"
        f"included = {included!r}\n"
        "if not set([original, *included]).issubset(sys.argv[1:]):\n"
        "    sys.exit('macOS allocation probe and production sources disagree')\n"
        f"os.execv({str(clang)!r}, [{str(clang)!r}, '-fsanitize=address', '-fno-omit-frame-pointer']"
        " + [replacement if arg == original else arg for arg in sys.argv[1:]"
        " if arg not in included])\n", encoding="utf-8")
    wrapper.chmod(0o755)
    install = root / "probe-install"
    install.mkdir()
    probe_compiler = install / "meo"
    subprocess.run([sys.executable, "-B", str(ROOT / "scripts" / "build.py"), "--clang", str(wrapper),
                    "--output", str(probe_compiler)], check=True, timeout=180)
    return probe_compiler


def archive_products(project, package):
    folder = project / package / "build"
    return {p.relative_to(folder): p.read_bytes() if p.is_file() else None for p in folder.rglob("*")}


def check_archive_failures(project, probe, run, env, package, thin):
    def build(status=0, **variables):
        result = run(package, "build", status=status, executable_compiler=probe,
                     environment=dict(env, **variables))
        counts = re.search(r"MEO_PROBE_ALLOCATIONS=(\d+) MEO_PROBE_OS_CALLS=(\d+)", result.stderr)
        if not counts or "AddressSanitizer" in result.stderr:
            raise RuntimeError(f"Archive probe did not finish cleanly: {result.stderr}")
        return tuple(map(int, counts.groups()))

    counts = build()
    before = archive_products(project, package)
    if not min(counts) or not before:
        raise RuntimeError(f"Empty archive probe: {counts}")
    member = project / "lib/extra/unused.o"
    if thin:
        # Reject after the first member has been captured, both before and
        # after transferring ownership of the second member to the packer.
        original = member.read_bytes()
        for data in (None, bytes(len(original))):
            try:
                if data is None:
                    member.unlink()
                else:
                    member.write_bytes(data)
                build(status=1)
                if archive_products(project, package) != before:
                    raise RuntimeError("Rejected thin member changed a published artifact")
            finally:
                member.write_bytes(original)
        print(f"PASS {package} missing and invalid unused object cleanup", flush=True)
    for variable, total in zip(("MEO_PROBE_FAIL_AT", "MEO_PROBE_OS_FAIL_AT"), counts):
        for index in range(1, total + 1):
            try:
                build(status=1, **{variable: str(index)})
                if archive_products(project, package) != before:
                    raise RuntimeError("Failed build changed a published artifact")
            except RuntimeError as error:
                raise RuntimeError(f"{package} {variable}={index}: {error}") from error
    if build() != counts:
        raise RuntimeError("Archive probe did not recover after fault injection")
    print(f"PASS macOS static {package}, {counts[0]} allocation and {counts[1]} I/O failures, "
          "zero live tracked allocations and no leaked descriptors", flush=True)


def wrong_framework_ordinal(image):
    """Keep every load command intact and change one chained import's ordinal."""
    import struct

    data = bytearray(image.read_bytes())
    position, fixups = 32, None
    dependencies = []
    for _ in range(struct.unpack_from("<I", data, 16)[0]):
        kind, length, offset = struct.unpack_from("<III", data, position)
        if kind in (0xc, 0x80000018, 0x8000001f, 0x80000023, 0x20):
            end = data.index(0, position + offset, position + length)
            dependencies.append(bytes(data[position + offset:end]))
        elif kind == 0x80000034:
            fixups = offset
        position += length
    system = dependencies.index(b"/usr/lib/libSystem.B.dylib") + 1
    if fixups is None or fixups < position:
        raise RuntimeError("Fixture lacks chained fixups after the load commands")
    imports, strings, count, fmt, encoding = struct.unpack_from("<IIIII", data, fixups + 8)
    if fmt != 1 or encoding:
        raise RuntimeError("Unexpected chained import format")
    for i in range(count):
        entry = fixups + imports + 4 * i
        value = struct.unpack_from("<I", data, entry)[0]
        if data.startswith(b"_CGColorSpaceGetTypeID\0", fixups + strings + (value >> 9)):
            ordinal = value & 0xff
            if not ordinal or b"/CoreGraphics.framework/" not in dependencies[ordinal - 1]:
                raise RuntimeError("Fixture is missing the original CoreGraphics binding")
            data[entry] = system
            image.write_bytes(data)
            return
    raise RuntimeError("Fixture lacks CGColorSpaceGetTypeID")


def check_archive_origin(root, project, clang, run, env, package, framework, probe):
    archive = project / "lib/provider.a"
    executable = project / "app/build/app"
    other = root / "competing.o"
    subprocess.run([clang, "-x", "c", "-c", "-", "-o", other], check=True, text=True, timeout=60,
                   input="long long add(long long a, long long b) { return 999; }\n")
    # Inject an otherwise valid dependency in the final link only. Its
    # framework-shaped install name must not be accepted by prefix alone.
    spurious = "/System/Library/Frameworks/MeoUnexpected.framework/Versions/A/MeoUnexpected"
    extra, caller = root / "extra.dylib", root / "caller.o"
    needle = b"CoreGraphics.framework/" if framework else b"libSystem.B.dylib"
    if framework:
        subprocess.run([clang, "-x", "c", "-", "-dynamiclib", f"-Wl,-install_name,{spurious}", "-o", extra],
                       check=True, text=True, timeout=60, input="int unexpected(void) { return 0; }\n")
        subprocess.run([clang, "-x", "c", "-", "-c", "-o", caller], check=True, text=True, timeout=60,
                       input="int unexpected(void); __attribute__((used)) int anchor(void) { return unexpected(); }\n")
    wrapper = root / "clang-archive"
    marker = root / "archive-case"
    wrapper.write_text(
        f"#!{sys.executable}\n"
        "import os, pathlib, subprocess, sys\n"
        f"{inspect.getsource(wrong_framework_ordinal) if framework else ''}\n"
        f"clang = {str(clang)!r}\n"
        "args = sys.argv[1:]\n"
        "if '-nostdlib' in args and '-o' in args and '-c' not in args:\n"
        "    action = os.environ['MEO_TEST_ACTION']\n"
        "    if action == 'staging':\n"
        f"        pathlib.Path({str(marker)!r}).write_text('unexpected linker launch')\n"
        "        sys.exit(2)\n"
        "    if action == 'cancel':\n"
        "        import signal, time\n"
        f"        pathlib.Path({str(marker)!r}).write_text(str(os.getpid()))\n"
        "        os.kill(os.getppid(), signal.SIGTERM)\n"
        "        time.sleep(8)\n"
        "        sys.exit(2)\n"
        "    if action == 'replace':\n"
        f"        pathlib.Path({str(archive)!r}).write_bytes(b'replaced')\n"
        "        os.execv(clang, [clang, *args])\n"
        "    image = pathlib.Path(args[args.index('-o')+1])\n"
        "    if action == 'mutate':\n"
        f"        staged = next(p for p in image.parent.glob('*.tbd') if {needle!r} in p.read_bytes())\n"
        "        staged.chmod(0o600)\n"
        "        data = staged.read_bytes()\n"
        "        staged.write_bytes(data)\n"
        "        staged.chmod(0o400)\n"
        "    elif action == 'spurious':\n"
        f"        args.extend([{str(caller)!r}, {str(extra)!r}])\n"
        "    elif action == 'compete':\n"
        f"        args.insert(0, {str(other)!r})\n"
        "    status = subprocess.call([clang, *args], close_fds=False)\n"
        "    if action == 'ordinal' and not status:\n"
        "        wrong_framework_ordinal(image)\n"
        f"    if action == 'spurious' and not status and {spurious.encode()!r} not in image.read_bytes():\n"
        "        sys.exit('linker dropped the unexpected dependency')\n"
        f"    pathlib.Path({str(marker)!r}).write_text(str(status))\n"
        "    sys.exit(status)\n"
        "os.execv(clang, [clang, *args])\n", encoding="utf-8")
    wrapper.chmod(0o755)
    env = dict(env, MEO_CLANG=str(wrapper))
    if package == "app":
        original = archive.read_bytes()
        try:
            run(package, "build", environment=dict(env, MEO_TEST_ACTION="replace"))
            if archive.read_bytes() != b"replaced":
                raise RuntimeError("Archive replacement probe missed the link step")
            result = subprocess.run([executable], cwd=root, check=True, capture_output=True, text=True, timeout=30)
            if result.stdout != "3\n":
                raise RuntimeError("Linked program did not use the captured archive")
        finally:
            archive.write_bytes(original)
        print("PASS captured archive survives replacement", flush=True)

    before = archive_products(project, package)
    preserved = "previous executable preserved" if package == "app" else "previous bundles preserved"
    actions = ["compete", "mutate"]
    if framework:
        actions.extend(["spurious", "ordinal"])
    for action in actions:
        result = run(package, "build", status=1, contains=preserved, environment=dict(env, MEO_TEST_ACTION=action))
        if not marker.exists() or marker.read_text() != "0" or not before or archive_products(project, package) != before:
            raise RuntimeError(f"{package} {action} must link successfully, then fail validation and preserve output")
        if action in ("spurious", "ordinal") and "could not verify native imports" not in result.stderr:
            raise RuntimeError(f"{package} {action} did not reach import verification: {result.stderr}")
        marker.unlink()
        print(f"PASS {package} rejected archive link after {action}", flush=True)

    def interrupt(action, instrumented):
        variables = dict(env, MEO_TEST_ACTION=action)
        if action == "staging":
            variables["MEO_PROBE_CANCEL_STAGING"] = "1"
        options = dict(executable_compiler=probe) if instrumented else {}
        result = run(package, "build", status=1, contains="macOS archive build interrupted",
                     environment=variables, **options)
        if preserved not in result.stderr or archive_products(project, package) != before:
            raise RuntimeError(f"Cancelled {package} {action} did not preserve output: {result.stderr}")
        if instrumented and ("MEO_PROBE_ALLOCATIONS=" not in result.stderr or "AddressSanitizer" in result.stderr):
            raise RuntimeError(f"Interrupted {package} {action} missed cleanup checks: {result.stderr}")
        if action == "staging":
            if marker.exists() or result.stderr.count("MEO_PROBE_INTERRUPTED_FRAMEWORK_WRITE") != 1:
                raise RuntimeError(f"{package} must stop during framework staging before linking: {result.stderr}")
            return
        pid = int(marker.read_text())
        marker.unlink()
        try:
            os.kill(pid, 0)
        except ProcessLookupError:
            pass
        else:
            raise RuntimeError("Cancelled archive link left the child alive")

    interrupt("cancel", False)
    if framework:
        interrupt("staging", True)
        interrupt("cancel", True)
        print(f"PASS {package} framework staging and linker interruption, restored signals and resources", flush=True)
    print(f"PASS {package} archive cancellation with child reaped", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True, help="C compiler for test probes")
    parser.add_argument("--reference-cc", type=Path, required=True)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--archive-only", action="store_true",
                      help="Check just the static provider and its instrumented rollback paths")
    mode.add_argument("--framework-archive-only", action="store_true",
                      help="Check CoreGraphics through a static provider and instrumented rollback paths")
    mode.add_argument("--thin-archive-only", action="store_true",
                      help="Check external Mach-O member capture, link and instrumented rollback")
    args = parser.parse_args()
    framework = args.framework_archive_only or args.thin_archive_only
    archive_only = args.archive_only or framework
    compiler, cc, clang = args.compiler.resolve(), args.cc.resolve(), args.reference_cc.resolve()
    unsafe = "--allow-unsafe-macos-native-snapshots"
    if not archive_only:
        subprocess.run([sys.executable, "-B", str(ROOT / "tests" / "stdlib/packages/library_stage_tests.py"),
                        "--compiler", str(compiler), "--cc", str(cc)],
                       check=True, timeout=300)
        for suite in (
            "stdlib/packages/package_independence_tests.py",
            "language/ownership/scoped_buffer_tests.py",
            "language/text/utf8_streaming_tests.py",
        ):
            subprocess.run([sys.executable, "-B", TESTS / suite,
                            "--compiler", compiler, "--cc", clang], check=True, timeout=300)
    with tempfile.TemporaryDirectory(prefix="meo-macos-package-", dir="/tmp") as directory:
        root = Path(directory).resolve()
        if args.framework_archive_only:
            check_sdk_projections(root, clang)
        project = root / "project café;$(touch injected)"
        temporary = root / "tmp"
        temporary.mkdir()
        env = dict(os.environ, MEO_CLANG=str(clang), TMPDIR=str(temporary))
        for name in (() if archive_only else ("package_compile_probe", "package_path_probe")):
            probe = root / name
            subprocess.run([str(cc), "-std=c99", "-I", str(ROOT / "compiler" / "include"),
                            "-I", str(ROOT / "driver"),
                            "-I", str(ROOT / "third_party" / "tomlc17"), "-o", str(probe),
                            str(input_path(f"{name}.c")), "-liconv"],
                           check=True, capture_output=True, timeout=60)
            subprocess.run([str(probe)], cwd=root, check=True, capture_output=True, timeout=30)

        def write(path, text):
            path = project / path
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text, encoding="utf-8")

        def run(package, *arguments, status=0, contains=None, environment=env, executable_compiler=compiler):
            result = subprocess.run([str(executable_compiler), *arguments], cwd=project / package, env=environment,
                                    capture_output=True, text=True, timeout=120)
            text = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in text):
                raise RuntimeError(f"{package} {arguments}: exit {result.returncode}\n{text}")
            leftovers = list((project / package / "build").glob(".meo-c-*.c"))
            leftovers += list((project / package / "build").glob(".meo-library-*"))
            leftovers += list((project / package / "build").glob("*.meo-??????"))
            leftovers += list((project / package).glob("meo.lock.tmp-*"))
            leftovers += list(temporary.iterdir())
            if leftovers:
                raise RuntimeError(f"Package build left temporary files: {leftovers}")
            return result

        def execute(executable, expected):
            result = subprocess.run([str(executable)], cwd=root, env=env, capture_output=True,
                                    text=True, timeout=30)
            if result.returncode or result.stdout != expected:
                raise RuntimeError(f"Unexpected package output: {result.stdout}{result.stderr}")

        app_manifest = ("[package]\nname = 'app'\nkind = 'application'\n"
                        "[dependencies]\nlib = { path = '../lib' }\n")
        lib_manifest = "[package]\nname = 'lib'\nkind = 'library'\n"
        app_source = "module app; import std.console { print }; import lib; void main() { print(lib.value()); }"
        lib_source = "module lib; public int64 value() { return 42; }"
        executable = project / "app" / "build" / "app"

        def write_provider():
            write("lib/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
            imports = "#include <CoreGraphics/CGColorSpace.h>\n" if framework else ""
            guard = "if (!CGColorSpaceGetTypeID()) return -1; " if framework else ""
            write("lib/provider.c", "#include <stdint.h>\n" + imports +
                  "int64_t add(int64_t a, int64_t b) { " + guard + "return a+b; }\n"
                  + ("" if args.thin_archive_only else "int meo_p3_lib_unexpected(void) { return 7; }\n"))

        def check_archive_packages(probe=None):
            folder = project / "lib"
            subprocess.run([clang, "-c", folder / "provider.c", "-o", folder / "provider.o"],
                           check=True, timeout=60)
            if args.thin_archive_only:
                from tests.interop.projects.native_thin_fixture import thin_archive
                write("lib/extra/unused.c", "int meo_p3_lib_unexpected(void) { return 7; }\n")
                subprocess.run([clang, "-c", folder / "extra/unused.c", "-o", folder / "extra/unused.o"],
                               check=True, timeout=60)
                entries = [(name, (folder / name).read_bytes()) for name in ("provider.o", "extra/unused.o")]
                (folder / "provider.a").write_bytes(
                    thin_archive(entries, symbols=[b"_add", b"_meo_p3_lib_unexpected"]))
            else:
                subprocess.run(["ar", "rcs", folder / "provider.a", folder / "provider.o"],
                               check=True, timeout=60)
            settings = "[native.platform.macos]\nframeworks = ['CoreGraphics']\n" if framework else ""
            write("lib/meo.toml", lib_manifest + "[native]\nheaders = ['api.h']\nlibraries = ['provider.a']\n" + settings)
            for package, modifier in (("app", "public"), ("lib", 'export "C"')):
                write("lib/src/lib/main.meo",
                      'module lib; extern "C" int64 add(int64 aValue, int64 bValue); '
                      + modifier + ' int64 value() { unsafe { return add(1, 2); } }')
                def check_product(result):
                    if package == "app":
                        execute(executable, "3\n")
                    else:
                        names = dylib_exports(Path(result.stdout.strip()) / "liblib.dylib")
                        if ("meo_p3_lib_value" not in names or "add" in names or
                                "meo_p3_lib_unexpected" in names or any(n.startswith("meo_witness_") for n in names)):
                            raise RuntimeError(f"Incorrect archive-backed library exports: {names}")

                for flags in ((), (unsafe,)):
                    result = run(package, "build", *flags)
                    if flags and "unsafe native snapshots have been removed" not in result.stderr:
                        raise RuntimeError("Retired unsafe flag did not warn for an archive")
                    check_product(result)
                if package == "app" and run("app", "run").stdout != "3\n":
                    raise RuntimeError("Static package did not run")
                if package == "app" or framework:
                    check_archive_origin(root, project, clang, run, env, package, framework, probe)
                    check_product(run(package, "build"))
                    print(f"PASS {package} rebuilt successfully after cancellation", flush=True)
                if probe:
                    check_archive_failures(project, probe, run, env, package, args.thin_archive_only)

        if archive_only:
            project.mkdir()
            run("", "create", "cli", "app")
            with (project / "app/meo.toml").open("a", encoding="utf-8") as manifest:
                manifest.write("\n[dependencies]\nlib = { path = '../lib' }\n")
            write("app/src/app/main.meo", app_source)
            write_provider()
            check_archive_packages(build_driver_probe(root, clang))
            return

        write("app/meo.toml", app_manifest)
        write("app/src/app/main.meo", app_source)
        write("lib/meo.toml", lib_manifest)
        write("lib/src/lib/main.meo", lib_source)
        run("app", "build", contains=str(executable))
        execute(executable, "42\n")
        pinned = "--require-pinned-native-libraries"
        run("app", "build", pinned)
        execute(executable, "42\n")
        run("app", "build", pinned, unsafe, contains="unsafe native snapshots have been removed")
        if (root / "injected").exists():
            raise RuntimeError("Package path was interpreted as a shell command")
        original = executable.read_bytes()
        write("app/src/app/main.meo", "module app; void main() { invalid; }")
        run("app", "build", status=1, contains="previous executable preserved")
        if executable.read_bytes() != original:
            raise RuntimeError("Invalid source replaced the previous executable")
        write("app/src/app/main.meo", app_source)
        run("app", "build", status=1, contains="could not start Clang",
            environment=dict(env, MEO_CLANG=str(root / "missing-clang")))
        if executable.read_bytes() != original:
            raise RuntimeError("Backend failure replaced the previous executable")
        run("app", "build", "--locked", status=1, contains="meo.lock is missing")
        run("app", "update", contains="updated meo.lock")
        run("app", "build", "--locked", "--offline")
        lockfile = project / "app" / "meo.lock"
        locked = lockfile.read_bytes()
        write("lib/meo.toml", lib_manifest + "[dependencies]\nextra = { path = '../extra' }\n")
        write("extra/meo.toml", "[package]\nname = 'extra'\nkind = 'library'\n")
        (project / "extra" / "src").mkdir()
        run("app", "build", "--locked", status=1, contains="meo.lock is stale")
        if lockfile.read_bytes() != locked:
            raise RuntimeError("Stale build modified the lockfile")
        write("lib/meo.toml", lib_manifest)
        lock_path = project / "app" / "build" / ".meo-build.lock"
        with lock_path.open("r+") as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            run("app", "build", status=1, contains="cannot lock package build")
        lock_path.unlink()
        write("lock-target", "untouched")
        lock_path.symlink_to(project / "lock-target")
        run("app", "build", status=1, contains="cannot lock package build")
        if (project / "lock-target").read_text(encoding="utf-8") != "untouched":
            raise RuntimeError("Package lock followed a symbolic link")
        lock_path.unlink()
        first_bundle = Path(run("lib", "build").stdout.strip())
        first_library, first_header = first_bundle / "liblib.dylib", first_bundle / "lib.h"
        original_library = first_library.read_bytes(), first_header.read_bytes()
        run("lib", "build", pinned)
        second_bundle = Path(run("lib", "build").stdout.strip())
        if first_bundle == second_bundle or (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Rebuilding changed the previous library bundle")
        run("lib", "build", status=1, contains="previous bundles preserved",
            environment=dict(env, MEO_CLANG=str(root / "missing-clang")))
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Library backend failure changed a previous bundle")
        write("lib/src/lib/main.meo", "module lib; invalid;")
        run("lib", "build", status=1, contains="previous bundles preserved")
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Invalid source changed a previous library bundle")
        write("lib/src/lib/main.meo", lib_source)

        baseline_objects = compile_clients(root, clang, clang, env)
        baseline_source = (BASELINE / "exports.meo").read_text(encoding="utf-8")
        write("baseline/meo.toml", "[package]\nname = 'exports'\nkind = 'library'\n")
        write("baseline/src/exports/main.meo", baseline_source)
        baseline_bundle = Path(run("baseline", "build").stdout.strip())
        baseline_library = baseline_bundle / "libexports.dylib"
        original_baseline_bytes = baseline_library.read_bytes()
        run_clients(root, baseline_objects, baseline_library, env, "macos")
        check_versions(root, clang, baseline_library, env, "macos")
        changed = baseline_source.replace("return aValue + bValue;", "return aValue + bValue + 1;")
        if changed == baseline_source:
            raise RuntimeError("Baseline negative control did not alter the source")
        write("baseline/src/exports/main.meo", changed)
        bad_bundle = Path(run("baseline", "build").stdout.strip())
        run_clients(root, baseline_objects, bad_bundle / baseline_library.name, env, "macos", negative=True)
        original_exports = dylib_exports(baseline_library)
        added_symbol = "meo_p7_exports_additive"
        additive_source = baseline_source + (
            '\nexport "C" int64 additive(int64 valueData) { return valueData + 77; }\n')

        def build_additive_library():
            write("baseline/src/exports/main.meo", additive_source)
            return Path(run("baseline", "build").stdout.strip()) / baseline_library.name

        exercise_additive_binary_upgrade(
            root, baseline_objects, baseline_library, build_additive_library, env,
            "macos", original_exports, added_symbol, dylib_exports)
        if baseline_library.read_bytes() != original_baseline_bytes:
            raise RuntimeError("The original ABI library changed during additive upgrade validation")

        write("exports/meo.toml", "[package]\nname = 'exports'\nkind = 'library'\n")
        write("exports/src/exports/main.meo",
              (ROOT / "tests" / "interop/export/runtime/c_exports.meo").read_text(encoding="utf-8"))
        export_bundle = Path(run("exports", "build").stdout.strip())
        export_library = export_bundle / "libexports.dylib"
        for fixture in ("c_export_consumer.c", "c_export_threads_consumer.c"):
            consumer = root / Path(fixture).stem
            version = ['-DMEO_TEST_HEADER="exports.h"'] if fixture == "c_export_consumer.c" else []
            subprocess.run([str(clang), "-std=c99", *version, "-I", str(export_bundle), "-o", str(consumer),
                            str(input_path(fixture)), "-pthread"],
                           check=True, capture_output=True, timeout=60)
            result = subprocess.run([str(consumer), str(export_library)], cwd=root, env=env,
                                    check=True, capture_output=True, text=True, timeout=60)
            if "PASS C consumer:" not in result.stdout:
                raise RuntimeError(f"Unexpected C consumer output: {result.stdout}{result.stderr}")
        linked_export = root / "c-export-linked"
        # Resolve the library's @rpath install name without a dyld environment override.
        subprocess.run([str(clang), "-std=c11", '-DMEO_TEST_HEADER="exports.h"',
                        "-I", str(export_bundle), "-o", str(linked_export),
                        str(ROOT / "tests" / "interop/export/providers/c_export_link_consumer.c"),
                        str(export_library), "-Xlinker", "-rpath", "-Xlinker",
                        str(export_bundle)], check=True, capture_output=True, timeout=60)
        subprocess.run([str(linked_export)], cwd=root, env=env, check=True, capture_output=True, timeout=60)
        cpp_export = root / "cpp-export-linked"
        subprocess.run([str(clang), "-std=c++11", "-I", str(export_bundle), "-o", str(cpp_export),
                        str(ROOT / "tests" / "interop/export/providers/c_export_header_cpp.cpp"),
                        str(export_library), "-Xlinker", "-rpath", "-Xlinker", str(export_bundle)],
                       check=True, capture_output=True, timeout=60)
        subprocess.run([str(cpp_export)], cwd=root, env=env, check=True, capture_output=True, timeout=60)

        write("lib/src/lib/main.meo", 'module lib; public export "C" int64 value() { return 42; }')
        write("scoped/meo.toml", "[package]\nname = 'scoped'\nkind = 'library'\n"
              "[dependencies]\nlib = { path = '../lib' }\n")
        write("scoped/src/scoped/main.meo",
              'module scoped; import lib; export "C" int64 value() { return lib.value(); }')
        scoped_bundle = Path(run("scoped", "build").stdout.strip())
        scoped_names = set(subprocess.run(["nm", "-gjU", str(scoped_bundle / "libscoped.dylib")],
                                          check=True, capture_output=True, text=True, timeout=30).stdout.splitlines())
        expected_scoped = {"_meo_p6_scoped_" + name for name in
                           ("abi_version", "context_create", "context_destroy", "last_error",
                            "last_error_message", "buffer_release", "value")}
        if scoped_names != expected_scoped:
            raise RuntimeError(f"Dependency exports leaked into the library ABI: {scoped_names ^ expected_scoped}")
        write("lib/src/lib/main.meo", lib_source)

        evil = root / "extra.c"
        evil.write_text("int meo_p3_lib_unexpected(void) { return 7; }\n", encoding="utf-8")
        unisolated_backend = root / "unisolated-backend"
        unisolated_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            "args = sys.argv[1:]\n"
            "if '-dynamiclib' in args:\n"
            "    i = args.index('-exported_symbols_list')\n"
            "    del args[i-1:i+3]\n"
            "    args.remove('-fvisibility=hidden')\n"
            f"    args.append({str(evil)!r})\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + args)\n", encoding="utf-8")
        unisolated_backend.chmod(0o755)
        run("lib", "build", status=1, contains="could not verify macOS library exports",
            environment=dict(env, MEO_CLANG=str(unisolated_backend)))
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Unexpected exports changed a previous library bundle")
        malformed_backend = root / "malformed-backend"
        malformed_backend.write_text(
            f"#!{sys.executable}\n"
            "import pathlib, struct, subprocess, sys\n"
            "args = sys.argv[1:]\n"
            f"status = subprocess.call([{str(clang)!r}, *args])\n"
            "if status or '-dynamiclib' not in args: sys.exit(status)\n"
            "path = pathlib.Path(args[args.index('-o') + 1])\n"
            "data = bytearray(path.read_bytes())\n"
            "u32 = lambda p: struct.unpack_from('<I', data, p)[0]\n"
            "position = 32\n"
            "for _ in range(u32(16)):\n"
            "    kind, length = u32(position), u32(position + 4)\n"
            "    if kind in (0x80000033, 0x80000022):\n"
            "        offset = u32(position + (8 if kind == 0x80000033 else 40))\n"
            "        data[offset] = 0xff\n"
            "        path.write_bytes(data)\n"
            "        sys.exit(0)\n"
            "    position += length\n"
            "sys.exit(1)\n", encoding="utf-8")
        malformed_backend.chmod(0o755)
        run("lib", "build", status=1, contains="could not verify macOS library exports",
            environment=dict(env, MEO_CLANG=str(malformed_backend)))
        if (first_library.read_bytes(), first_header.read_bytes()) != original_library:
            raise RuntimeError("Malformed Mach-O changed a previous library bundle")
        write("app/src/app/main.meo",
              "module app; class Item {} void main() { own Set<weak Item> items = new Set<weak Item>(); }")
        run("app", "build", "--no-weak-sets", status=1, contains="weak sets are disabled")
        write("app/src/app/main.meo", app_source)

        write_provider()
        provider = project / "lib" / "provider.dylib"
        subprocess.run([str(clang), "-dynamiclib", "-o", str(provider), str(project / "lib" / "provider.c")],
                       check=True, capture_output=True, timeout=60)
        write("lib/meo.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.meo",
              'module lib; extern "C" int64 add(int64 aValue, int64 bValue); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        lockfile.unlink()
        run("app", "build")
        execute(executable, "3\n")
        no_snapshot_backend = root / "no-snapshot-backend"
        no_snapshot_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, sys\n"
            "if '-c' not in sys.argv and any(arg.startswith('/dev/fd/') for arg in sys.argv):\n"
            "    sys.exit(10)\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n", encoding="utf-8")
        no_snapshot_backend.chmod(0o755)
        for package in ("app", "lib"):
            run(package, "build", unsafe, contains="unsafe native snapshots have been removed",
                environment=dict(env, MEO_CLANG=str(no_snapshot_backend)))
        execute(executable, "3\n")
        prior_executable = executable.read_bytes()
        for package in ("app", "lib"):
            for options in ([], [unsafe]):
                run(package, "build", pinned, *options, status=1,
                    contains="macOS runtime identity pinning for native libraries is not available")
                if executable.read_bytes() != prior_executable or (
                        first_library.read_bytes(), first_header.read_bytes()) != original_library:
                    raise RuntimeError("Rejected runtime identity requirement changed previous package output")
        check_archive_packages()
        write("lib/meo.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.meo",
              'module lib; extern "C" int64 add(int64 aValue, int64 bValue); '
              'export "C" int64 value() { unsafe { return add(1, 2); } }')
        native_bundle = Path(run("lib", "build").stdout.strip())
        native_library = native_bundle / "liblib.dylib"
        native_consumer = root / "native-consumer.c"
        native_consumer.write_text(
            '#include "lib.h"\n'
            'int main(void) { meo_context *c = 0; int64_t value = 0; '
            'if (meo_p3_lib_context_create(&c) || meo_p3_lib_value(c, &value) || value != 3) return 1; '
            'return meo_p3_lib_context_destroy(c) != MEO_OK; }\n', encoding="utf-8")
        native_executable = root / "native-consumer"
        subprocess.run([str(clang), "-std=c99", "-I", str(native_bundle), "-o", str(native_executable),
                        str(native_consumer), str(native_library), "-Xlinker", "-rpath", "-Xlinker",
                        str(native_bundle)], check=True, capture_output=True, timeout=60)
        execute(native_executable, "")
        native_names = set(subprocess.run(["nm", "-gjU", str(native_library)], check=True, capture_output=True,
                                          text=True, timeout=30).stdout.splitlines())
        expected_names = {"_meo_p3_lib_" + name for name in
                          ("abi_version", "context_create", "context_destroy", "last_error",
                           "last_error_message", "buffer_release", "value")}
        if native_names != expected_names:
            raise RuntimeError(f"Native provider leaked exports: {native_names ^ expected_names}")
        retained = native_library.read_bytes(), (native_bundle / "lib.h").read_bytes()
        collision = project / "lib" / "collision.dylib"
        subprocess.run([str(clang), "-dynamiclib", "-install_name", "@rpath/liblib.dylib", "-o",
                        str(collision), str(project / "lib" / "provider.c")],
                       check=True, capture_output=True, timeout=60)
        write("lib/meo.toml", lib_manifest +
              "[native]\nheaders = ['api.h']\nlibraries = ['collision.dylib']\n")
        run("lib", "build", status=1, contains="conflicts with the output library")
        if (native_library.read_bytes(), (native_bundle / "lib.h").read_bytes()) != retained:
            raise RuntimeError("Conflicting provider changed a previous library bundle")
        write("lib/meo.toml", lib_manifest +
              "[native]\nheaders = ['api.h', './api.h']\nlibraries = ['provider.dylib', './provider.dylib']\n")
        write("lib/src/lib/main.meo",
              'module lib; extern "C" int64 add(int64 aValue, int64 bValue); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        probe_compiler = build_driver_probe(root, clang)
        result = run("app", "build", executable_compiler=probe_compiler)
        match = re.search(r"MEO_PROBE_ALLOCATIONS=(\d+)", result.stderr)
        os_match = re.search(r"MEO_PROBE_OS_CALLS=(\d+)", result.stderr)
        if not match or int(match.group(1)) < 4 or not os_match or int(os_match.group(1)) < 5:
            raise RuntimeError(f"Allocation probe did not exercise native linking: {result.stderr}")
        probe_binary = executable.read_bytes()
        for failure in range(1, int(match.group(1)) + 1):
            run("app", "build", status=1, executable_compiler=probe_compiler,
                environment=dict(env, MEO_PROBE_FAIL_AT=str(failure)))
            if executable.read_bytes() != probe_binary:
                raise RuntimeError("Driver allocation failure replaced the previous executable")
        for failure in range(1, int(os_match.group(1)) + 1):
            run("app", "build", status=1, executable_compiler=probe_compiler,
                environment=dict(env, MEO_PROBE_OS_FAIL_AT=str(failure)))
            if executable.read_bytes() != probe_binary:
                raise RuntimeError("Driver I/O failure replaced the previous executable")
        write("lib/src/lib/main.meo",
              'module lib; extern "C" int64 add(int64 aValue, int64 bValue); '
              'export "C" int64 value() { unsafe { return add(1, 2); } }')
        result = run("lib", "build", executable_compiler=probe_compiler)
        match = re.search(r"MEO_PROBE_ALLOCATIONS=(\d+)", result.stderr)
        os_match = re.search(r"MEO_PROBE_OS_CALLS=(\d+)", result.stderr)
        if not match or not os_match:
            raise RuntimeError(f"Library allocation probe did not report its counts: {result.stderr}")
        for variable, count in (("MEO_PROBE_FAIL_AT", int(match.group(1))),
                                ("MEO_PROBE_OS_FAIL_AT", int(os_match.group(1)))):
            for failure in range(1, count + 1):
                run("lib", "build", status=1, executable_compiler=probe_compiler,
                    environment=dict(env, **{variable: str(failure)}))
                if (native_library.read_bytes(), (native_bundle / "lib.h").read_bytes()) != retained:
                    raise RuntimeError("Library failure changed a previous bundle")
        result = run("lib", "build", status=1, executable_compiler=probe_compiler,
                     environment=dict(env, MEO_PROBE_RENAME_COLLISION="1"))
        match = re.search(r"MEO_PROBE_COLLISION=(\d+):(.+)", result.stderr)
        if not match or Path(match.group(2)).stat().st_ino != int(match.group(1)) or list(Path(match.group(2)).iterdir()):
            raise RuntimeError(f"Library publication replaced a collision: {result.stderr}")
        write("lib/src/lib/main.meo",
              'module lib; extern "C" int64 add(int64 aValue, int64 bValue); '
              'public int64 value() { unsafe { return add(1, 2); } }')
        source = root / "direct.meo"
        source.write_text('import std.console { print }; extern "C" int64 add(int64 aValue, int64 bValue); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        direct = subprocess.run([str(probe_compiler), "--c-header", str(project / "lib" / "api.h"),
                                 "--native-lib", str(provider), str(source)],
                                cwd=root, env=env, capture_output=True, text=True, timeout=120)
        if direct.returncode or "MEO_PROBE_ALLOCATIONS=" not in direct.stderr:
            raise RuntimeError(f"Source-build allocation probe failed: {direct.stderr}")
        execute(source.with_suffix(""), "3\n")
        provider_bytes = provider.read_bytes()
        replacing_backend = root / "replacing-backend"
        replacing_backend.write_text(
            f"#!{sys.executable}\n"
            "import os, pathlib, sys\n"
            "if '-c' not in sys.argv:\n"
            "    pathlib.Path(os.environ['MEO_TEST_PROVIDER']).write_bytes(b'replaced')\n"
            f"os.execv({str(clang)!r}, [{str(clang)!r}] + sys.argv[1:])\n", encoding="utf-8")
        replacing_backend.chmod(0o755)
        try:
            run("app", "build", unsafe, environment=dict(env, MEO_CLANG=str(replacing_backend),
                                                  MEO_TEST_PROVIDER=str(provider)))
        finally:
            provider.write_bytes(provider_bytes)
        execute(executable, "3\n")
        native_binary = executable.read_bytes()
        write("lib/api.h", "#include <stdint.h>\ndouble add(int64_t, int64_t);\n")
        run("app", "build", unsafe, status=1, contains="C header")
        if executable.read_bytes() != native_binary:
            raise RuntimeError("Invalid native header replaced the previous executable")
        write("lib/api.h", "#include <stdint.h>\nint64_t add(int64_t, int64_t);\n")
        provider.rename(project / "lib" / "saved.dylib")
        try:
            run("app", "build", status=1, contains="must name a file inside the package")
            if executable.read_bytes() != native_binary:
                raise RuntimeError("Missing native library replaced the previous executable")
        finally:
            (project / "lib" / "saved.dylib").rename(provider)
        provider.rename(root / "outside.dylib")
        (project / "lib" / "escape.dylib").symlink_to(root / "outside.dylib")
        write("lib/meo.toml", lib_manifest +
              "[native]\nheaders = ['api.h']\nlibraries = ['escape.dylib']\n")
        run("app", "build", status=1, contains="must name a file inside the package")
        if executable.read_bytes() != native_binary:
            raise RuntimeError("Escaped native library replaced the previous executable")
        if (root / "injected").exists():
            raise RuntimeError("Native package path was interpreted as a shell command")
        print("PASS macOS packages, standalone C libraries, native dependencies, and output safety")


if __name__ == "__main__":
    main()
