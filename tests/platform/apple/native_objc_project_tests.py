"""Phase 15.2F. Author a private Objective-C implementation and deliver only C inputs."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_delivery_tests import ROOT, WINDOWS, run
from tests.interop.projects.native_project_tests import MAC, digest, published, put

FIX = ROOT / "tests/platform/apple/objc152f"
LIB = "badge.dll" if WINDOWS else "libbadge.dylib" if MAC else "libbadge.so"
EXPECTED = "7\n0\n8\n8\n8\n8\n7\n7\n1\n0"
FLAGS = ["-std=c17", "-Wall", "-Wextra", "-Werror"]


def checked(args, cwd, env):
    result = subprocess.run(args, cwd=cwd, env=env, text=True, capture_output=True, timeout=90)
    if result.returncode or result.stderr.strip() or result.stdout.strip() != EXPECTED:
        raise RuntimeError((args, result.returncode, result.stdout, result.stderr))
    return result.stdout.strip()


def inspect_mac(binary, env, apple):
    def tool(name, *args):
        return run("/usr/bin/" + name, *args, binary.name, cwd=binary.parent, env=env)
    symbols = sorted(tool("nm", "-gjU").splitlines())
    expected = sorted("_" + name for name in re.findall(
        r"^BADGE_API .*?(badge_\w+)\(", (FIX / "badge.h").read_text(), re.M))
    identity = tool("otool", "-D").splitlines()[1:]
    commands = tool("otool", "-l")
    minimum = re.findall(r"^\s+minos\s+(\S+)", commands, re.M)
    libraries = [line.strip().split(" (compatibility")[0] for line in tool("otool", "-L").splitlines()[2:]]
    if (not expected or symbols != expected or identity != ["@loader_path/" + LIB] or
            tool("lipo", "-archs") != "arm64" or minimum != ["11.0"] or
            not all(name.startswith(("/usr/lib/", "/System/Library/Frameworks/")) for name in libraries)
            or apple != any("/Foundation.framework/" in name for name in libraries)):
        raise RuntimeError(("unexpected adapter deployment", symbols, identity, minimum, libraries))
    return dict(exports=symbols, install_name=identity[0], minos=minimum[0], dependencies=libraries)


def ownership(compiler, folder, env, link):
    """Run the wrapper under the runtime allocation ledger, including fatal unwinds."""
    source = (FIX / "badge.meo").read_text().replace("module badge;", "").replace("public ", "")
    source += (FIX / "checks.meo").read_text().replace("public ", "")
    source += '\nvoid main() { if (snapshot("Meo", 7) != 7 || checkCleanup() != 0) { throw StopBadge(); } }\n'
    put(folder / "test.meo", source)
    run(compiler, "--emit-c", "--c-header", folder / "badge.h", "--native-lib", folder / LIB,
        "test.meo", "program.c", cwd=folder, env=env)
    flags = ["-DBADGE_TESTING", "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"]
    exe = folder / ("owner" + compiler.suffix)
    if WINDOWS:
        from tests.support.test_support import build_windows_executable
        build_windows_executable(compiler, exe, [FIX / "probe.c", *link], folder,
                                 include_dirs=[folder, FIX.parent], extra_flags=flags)
    else:
        run("/usr/bin/clang", "-std=c99", "-I", folder, "-I", FIX.parent, *flags,
            FIX / "probe.c", *link, "-pthread", "-lm", "-o", exe, cwd=folder, env=env)

    def observe(*args):
        p = subprocess.run([exe, *args], cwd=folder, env=env, text=True, capture_output=True, timeout=20)
        if (not re.search(r"^peak \d+ final 0$", p.stderr, re.M)
                or not re.search(r"^badge owners (\d+) released \1$", p.stderr, re.M)
                or p.returncode not in (0, 1) or (p.returncode and not re.search(
                    r"MEO (object allocation|string allocation|exception storage|out of memory|native .*allocation)",
                    p.stderr))):
            raise RuntimeError(p)
        return p

    result = observe("count")
    count = re.search(r"^allocation attempts (\d+)$", result.stderr, re.M)
    if result.returncode or not count or "badge owners 8 released 8" not in result.stderr:
        raise RuntimeError(result)
    sites = int(count[1])
    if not 0 < sites <= 64:
        raise RuntimeError(("unexpected allocation probe size", sites))
    for i in range(1, sites + 1):
        observe(str(i), "repeat")
    print("PASS", sites, "runtime allocation sites, zero live bytes and balanced owners", flush=True)
    return sites


def author(compiler, folder, pkg, apple, env, sanitize):
    """Build outside the package. Only the header and shared library cross over."""
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    flags = [*FLAGS, "-DBADGE_TESTING"]
    if WINDOWS:
        flags += ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                  "--sysroot=" + str(compiler.parent / "mingw"),
                  "--ld-path=" + str(cc.parent / "ld.lld.exe"), "-rtlib=libgcc"]
        shared, link = ["-shared", "-Wl,--out-implib,badge.lib"], ["badge.lib"]
    elif MAC:
        cc = Path("/usr/bin/clang")
        flags += ["-arch", "arm64", "-mmacosx-version-min=11.0", "-fvisibility=hidden"]
        shared, link = ["-dynamiclib", "-install_name", "@loader_path/" + LIB], [LIB]
    else:
        flags += ["-fPIC", "-fvisibility=hidden", "-pthread"]
        shared, link = ["-shared", "-Wl,-soname," + LIB], [LIB, "-Wl,-rpath,$ORIGIN"]
    put(folder / "badge.h", "#ifndef BADGE_TESTING\n#define BADGE_TESTING 1\n#endif\n" +
        (FIX / "badge.h").read_text())
    sources = [FIX / "badge.c", FIX / ("apple.m" if apple else "control.c")]
    extension = ["-fobjc-arc", "-fobjc-arc-exceptions", "-fblocks", "-framework", "Foundation"] if apple else []
    run(cc, *flags, *shared, "-DBADGE_BUILD", *sources, *extension, "-o", LIB, cwd=folder, env=env)
    binary = folder / LIB
    record = inspect_mac(binary, env, apple) if MAC else {}
    run(cc, *flags, FIX / "client.c", *link, "-o", "client" + compiler.suffix, cwd=folder, env=env)
    record["client"] = checked([folder / ("client" + compiler.suffix)], folder, env)
    record["allocation_sites"] = ownership(compiler, folder, env, link)
    if sanitize:
        if WINDOWS:
            raise RuntimeError("use the POSIX host compiler for sanitizers")
        # Keep the instrumented library and its runtime out of the shipped package.
        run("/usr/bin/clang", *flags, "-DBADGE_BUILD", "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", FIX / "client.c", *sources,
            *extension, "-o", "instrumented", cwd=folder, env=env)
        checked([folder / "instrumented"], folder,
                dict(env, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"))
        record["sanitizers"] = "ASan, UBSan" if MAC else "ASan, UBSan, LSan"
    shutil.copyfile(folder / "badge.h", pkg / "badge.h")
    shutil.copyfile(binary, pkg / LIB)
    record.update(library=digest(binary), header=digest(pkg / "badge.h"))
    return record


def incompatible(original):
    # Change only the machine field, leaving name and symbol metadata intact.
    data = bytearray(original)
    if MAC:
        struct.pack_into("<I", data, 4, 0x01000007)
    elif WINDOWS:
        struct.pack_into("<H", data, struct.unpack_from("<I", data, 60)[0] + 4, 0xaa64)
    else:
        struct.pack_into("<H", data, 18, 183)
    if data == original:
        raise RuntimeError("expected the native host architecture")
    return data


def exercise(compiler, root, apple, sanitize):
    stage, original = root / "staging", root / "original"
    stage.mkdir()
    original.mkdir()
    env = dict(os.environ, TMPDIR=str(stage), TEMP=str(stage), TMP=str(stage))
    for key in ("MEO_CLANG", "SDKROOT", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"):
        env.pop(key, None)
    run(compiler, "create", "cli", "addapp", cwd=original, env=env)
    app, pkg = original / "addapp", original / "badge"
    (pkg / "src/badge").mkdir(parents=True)
    with (app / "meo.toml").open("a", encoding="utf8") as file:
        file.write('\n[dependencies]\nbadge={path="../badge"}\n')
    put(pkg / "meo.toml", '[package]\nname="badge"\nkind="library"\n[native]\n'
        f'headers=["badge.h"]\nlibraries=["{LIB}"]\n')
    put(pkg / "src/badge/main.meo", (FIX / "badge.meo").read_text() + "\n" + (FIX / "checks.meo").read_text())
    shutil.copyfile(FIX / "main.meo", app / "src/addapp/main.meo")
    with tempfile.TemporaryDirectory(dir=root, prefix="author ") as temp:
        record = author(compiler, Path(temp), pkg, apple, env, sanitize)
    print("PASS author exports and C client" if MAC else "PASS portable C client", flush=True)
    relocated = original.rename(root / "relocated caf\u00e9")
    app, pkg = relocated / "addapp", relocated / "badge"
    lib = pkg / LIB
    data = lib.read_bytes()
    lib.unlink()
    isolated = root / "analysis"
    isolated.mkdir()
    analysis = shutil.copy2(compiler, isolated / compiler.name)
    shutil.copytree(compiler.parent / "stdlib", isolated / "stdlib")
    quiet = dict(env, PATH=str(isolated), MEO_CLANG=str(root / "missing"))
    snapshot = _snapshot(relocated)
    message = run(analysis, "check", cwd=app, env=quiet)
    problems = open_diagnostics(analysis, app, quiet)
    after = _snapshot(relocated)
    if message or problems or snapshot != after:
        changed = [str(p) for p in snapshot.keys() | after.keys() if snapshot.get(p) != after.get(p)]
        raise RuntimeError(("analysis", message, problems, changed))
    lib.write_bytes(data)
    print("PASS read-only analysis without Clang or provider", flush=True)
    run(compiler, "update", cwd=app, env=env)
    offline = relocated.rename(root / "offline consumer")
    app, pkg = offline / "addapp", offline / "badge"
    lib = pkg / LIB
    for mode, flags in (("release", []), ("debug", ["--debug"])):
        cmd = [compiler, "build", "--locked", "--offline", *flags]
        product = Path(run(*cmd, cwd=app, env=env))
        deployed = product.parent / LIB
        shutil.copyfile(lib, deployed)
        runtime = dict(env)
        if not MAC and not WINDOWS:
            runtime["LD_LIBRARY_PATH"] = str(product.parent)
        observed = checked([product], root, runtime)
        if mode == "release":
            if run(compiler, "run", cwd=app, env=runtime) != observed:
                raise RuntimeError("meo run changed the result")
        if MAC:
            dependencies = run("/usr/bin/otool", "-L", product, cwd=root, env=env)
            if "@loader_path/" + LIB not in dependencies or "Foundation.framework" in dependencies:
                raise RuntimeError(("adapter dependency escaped into the application", dependencies))
        saved = published(app)
        if mode == "debug" and "debug/addapp.meodbg.json" not in saved:
            raise RuntimeError("missing debug map")
        failures = {}
        for label, bad in (("missing", None), ("incompatible", incompatible(data))):
            if bad is None:
                lib.unlink()
            else:
                lib.write_bytes(bad)
            try:
                rejected = subprocess.run(cmd, cwd=app, env=env, capture_output=True, text=True, timeout=90)
                reason = "native.libraries path" if bad is None else "incompatible"
                lines = [line for line in rejected.stderr.splitlines() if reason in line]
                if (rejected.returncode != 1 or rejected.stdout or not lines or
                        (bad is None and LIB not in lines[0]) or
                        "previous executable preserved" not in rejected.stderr or
                        published(app) != saved or any(stage.iterdir())):
                    raise RuntimeError((label, rejected, list(stage.iterdir())))
                failures[label] = lines[0].replace(str(root), "<root>")
                checked([product], root, runtime)
            finally:
                lib.write_bytes(data)
        repaired = Path(run(*cmd, cwd=app, env=env))
        if (checked([repaired], root, runtime) != record["client"] or any(stage.iterdir())
                or digest(lib) != record["library"]):
            raise RuntimeError("repair changed result or left temporary files")
        record[mode] = dict(output=observed, rejected=failures, preserved=saved, repaired=digest(repaired))
        print("PASS", mode, "relocation, cleanup, missing and incompatible providers, repair", flush=True)
    return record


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    result = dict(host=sys.platform, compiler=digest(compiler))
    for kind in (["control", "objective-c"] if MAC else ["control"]):
        with tempfile.TemporaryDirectory(prefix="meo badge ") as folder:
            result[kind] = exercise(compiler, Path(folder).resolve(), kind == "objective-c", args.sanitize)
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")
