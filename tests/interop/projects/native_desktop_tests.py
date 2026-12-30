"""Phase 15.2G-H. Private Apple providers, portable controls and offline CLI projects."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from tests.platform.apple.native_objc_binding_tests import LIB, MAC, consume, digest, put
from tests.platform.apple.native_objc_final_tests import author, distribution, probe, observe, sweep
from tests.platform.apple.native_objc_baseline import toolchain
from tests.platform.apple.native_objc_ownership_tests import compile_client, instrument
from tests.interop.projects.native_delivery_tests import WINDOWS, ROOT, run
from tests.stdlib.packages.library_package_tests import pe_exports, elf_exports

SWIFT = ROOT / "tests/platform/apple/swift152g"
WINDOW = ROOT / "tests/platform/apple/window152h"


def swift_build(compiler, folder, audit, sanitize=False):
    cc, target, ld = toolchain(compiler)
    flags = [*target, "-std=c17", "-O2", "-Wall", "-Wextra", "-Werror", "-DMG_BUILD"]
    if audit:
        flags.append("-DMG_TEST")
    folder.mkdir()
    pkg = folder / "meter"
    src = pkg / "src/meter"
    src.mkdir(parents=True)
    for name, dest in (("meter.meo", "main.meo"), ("bindings.meo", "bindings.meo")):
        shutil.copyfile(SWIFT / name, src / dest)
    binary = pkg / LIB
    put(pkg / "meo.toml", f'[package]\nname="meter"\nkind="library"\n[native]\nheaders=["bindings.h"]\nlibraries=["{LIB}"]\n')
    header = (SWIFT / "bindings.h").read_text()
    if audit:
        header = "#define MG_TEST 1\n" + header
    else:
        header = header.partition("#ifdef MG_TEST")[0]
    put(pkg / "bindings.h", header)
    names = set(re.findall(r"^MG_API .*?\b(meter_\w+)\(", header, re.M))
    info = dict(header=digest(pkg / "bindings.h"), exports=sorted(names))
    if MAC:
        def tool(*args):
            return run("/usr/bin/xcrun", *args, cwd=folder)
        info.update(swift=tool("swiftc", "--version"), sdk=tool("--show-sdk-version"))
        put(folder / "exports", "".join("_" + n + "\n" for n in sorted(names)))
        swift = ["swiftc", "-target", "arm64-apple-macosx11.0", "-parse-as-library", "-O",
                 "-module-name", "SwiftMeter", *(["-D", "MG_TEST"] if audit else [])]
        tool(*swift, "-emit-objc-header-path", "SwiftMeter.h", "-emit-object", SWIFT / "Meter.swift",
             "-o", "meter.o")
        generated = folder / "SwiftMeter.h"
        info["swift_header"] = digest(generated)
        info["declarations"] = re.findall(r"^SWIFT_EXTERN .*mg_.*?;", generated.read_text(), re.M)
        if len(info["declarations"]) != len(names):
            raise RuntimeError(info)
        run(cc, *flags, "-I", folder, "-c", SWIFT / "bridge.c", "-o", "bridge.o", cwd=folder)
        tool("swiftc", "-target", "arm64-apple-macosx11.0", "-emit-library", "meter.o", "bridge.o",
             "-Xlinker", "-exported_symbols_list", "-Xlinker", "exports", "-Xlinker", "-install_name",
             "-Xlinker", "@loader_path/" + LIB, "-o", binary)
        actual = {s[1:] for s in tool("nm", "-gjU", binary).splitlines()}
        loads = tool("otool", "-l", binary)
        deps = [s.strip().split(" (")[0] for s in tool("otool", "-L", binary).splitlines()[1:]]
        paths = re.findall(r"^\s+path (\S+) \(offset", loads, re.M)
        if (deps[0] != "@loader_path/" + LIB or re.findall(r"^\s+minos\s+(\S+)", loads, re.M) != ["11.0"]
                or any(not s.startswith(("/usr/lib/", "/System/Library/")) for s in deps[1:])
                or any(p != "/usr/lib/swift" for p in paths) or not any("libswiftCore" in s for s in deps)):
            raise RuntimeError((deps, paths))
        info.update(install_name=deps[0], dependencies=deps[1:], rpaths=paths, minimum="11.0",
                    versions=[s.strip() for s in tool("otool", "-L", binary).splitlines() if "libswift" in s])
        if not audit:
            # Use a disposable image and dlopen so a dyld rejection cannot abort the test process.
            shutil.copyfile(binary, folder / "missing.dylib")
            dep = next(n for n in deps if "libswiftCore" in n)
            tool("install_name_tool", "-change", dep, "@loader_path/gone.dylib", "missing.dylib")
            run("/usr/bin/codesign", "-s", "-", "-f", "missing.dylib", cwd=folder)
            run(sys.executable, "-B", "-c", "import ctypes; ctypes.CDLL('./missing.dylib')",
                cwd=folder, error="gone.dylib")
        link = [LIB]
    else:
        shared = ["-shared"] if WINDOWS else ["-shared", "-fvisibility=hidden", "-fPIC", "-Wl,-soname,"+LIB]
        run(cc, *flags, *shared, SWIFT / "control.c", *ld, "-o", binary, cwd=folder)
        actual = pe_exports(binary) if WINDOWS else elf_exports(binary)
        link = [LIB] if WINDOWS else [LIB, "-Wl,-rpath,$ORIGIN"]
    if names != actual:
        raise RuntimeError((names, actual))
    info["library"] = digest(binary)
    info["bytes"] = binary.stat().st_size
    shutil.copyfile(binary, folder / LIB)
    client = folder / ("client"+compiler.suffix)
    run(cc, *flags, SWIFT / "client.c", *ld, *link, "-o", client, cwd=folder)
    if run(client, cwd=folder) != "8":
        raise RuntimeError("native copy failed")
    if sanitize:
        san = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
        if MAC:
            tool(*swift, "-sanitize=address", "-emit-object", SWIFT / "Meter.swift", "-o", "san.o")
            run(cc, *flags, "-I", folder, *san, "-c", SWIFT / "bridge.c", "-o", "b.o", cwd=folder)
            run(cc, *flags, *san, "-c", SWIFT / "client.c", "-o", "c.o", cwd=folder)
            tool("swiftc", "-sanitize=address", "san.o", "b.o", "c.o", "-o", "san")
        else:
            run(cc, *flags, *san, SWIFT / "client.c", SWIFT / "control.c", "-o", "san", cwd=folder)
        p = subprocess.run([folder / "san"], cwd=folder, text=True, capture_output=True, timeout=30,
                           env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"))
        if p.returncode or p.stdout.strip() != "8" or re.search("Sanitizer|runtime error", p.stderr):
            raise RuntimeError(p)
    return pkg, info


def scenario(compiler, pkg, fixture, folder, mode):
    # Keep the mode selector out of the provider's published C ABI.
    source = folder / ("scenario" + str(mode))
    source.mkdir()
    shutil.copyfile(pkg / LIB, source / LIB)
    # The C probe includes allocation_probe.c through its fixture parent.
    test = fixture / "probe.meo"
    return probe(compiler, pkg, fixture, source, extra_source=test.read_text().replace("trial_mode()", str(mode)))


def publish(pkg, destination, library_hash):
    """Publish an immutable version, leaving earlier directories available for rollback."""
    destination = Path(destination)
    if destination.exists() or destination.is_symlink():
        raise FileExistsError(f"choose a new version directory: {destination}")
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix=".meter-stage-") as stage:
        copy = Path(stage) / "meter"
        shutil.copytree(pkg, copy)
        files = {p.relative_to(copy).as_posix() for p in copy.rglob("*") if p.is_file()}
        if (files != {"meo.toml", "bindings.h", LIB, "src/meter/main.meo", "src/meter/bindings.meo"}
                or digest(copy / LIB) != library_hash or b"meter_count" in (copy / "bindings.h").read_bytes()):
            raise ValueError("incomplete or unexpected Meter package")
        copy.rename(destination)


def swift(compiler, work, sanitize, export=None):
    folder = work / "audit"
    pkg, audit = swift_build(compiler, folder, True, sanitize)
    exe = scenario(compiler, pkg, SWIFT, folder, 0)
    managed, normal = sweep(exe, "")
    if "objects 2 released 1" not in normal:
        raise RuntimeError(normal)
    cases = {}
    for case, mode in (("cancel", 1), ("stale", 2), ("shutdown", 3)):
        exe = scenario(compiler, pkg, SWIFT, folder, mode)
        text = observe(exe, mode, output="ready" if mode == 1 else "",
                       fatal="MEO native view invalid" if mode == 2 else "")
        if "objects 1 released 1" not in text:
            raise RuntimeError(text)
        cases[case] = "1 released"
    print("PASS staged UTF-8, retained handle, failed transfer, cancellation and stale view", managed, flush=True)
    pkg, report = swift_build(compiler, work / "author", False)
    report.update(managed=managed, audit=audit, cases=cases, route="Swift" if MAC else "C control")
    clean = work / "consumer"
    clean.mkdir()
    dest = work / "meter"
    publish(pkg, dest, report["library"])
    previous = {p: digest(p) for p in dest.rglob("*") if p.is_file()}
    try:
        publish(pkg, work / "bad-update", "invalid")
    except ValueError as error:
        if "unexpected Meter" not in str(error):
            raise
    else:
        raise RuntimeError("invalid package published")
    if ((work / "bad-update").exists() or list(work.glob(".meter-stage-*")) or
            previous != {p: digest(p) for p in dest.rglob("*") if p.is_file()}):
        raise RuntimeError("failed update affected publication")
    report["published"] = {p.relative_to(dest).as_posix(): h for p, h in previous.items()}
    report.update(consume(compiler, dest, clean, SWIFT, "8", missing=True))
    if export:
        publish(dest, export, report["library"])
    return report


def window(compiler, work, sanitize, focused):
    if focused:
        if not MAC:
            raise RuntimeError("focused AppKit test requires a Mac")
        status = run("/usr/sbin/ioreg", "-n", "Root", "-d1", cwd=work)
        if 'CGSSessionScreenIsLocked"=Yes' in status:
            raise RuntimeError("locked Mac, focused window check remains open")
    root = work / "author"
    shutil.copytree(WINDOW, root)
    pkg, signed = author(compiler, root, work)
    result = dict(distribution=distribution(compiler, pkg, signed),
                  route=("focused injected" if focused else "offscreen AppKit") if MAC else "software")
    folder = work / "ledger"
    folder.mkdir()
    shutil.copyfile(pkg / LIB, folder / LIB)
    client = compile_client(compiler, pkg, folder, "client", fixture=WINDOW)
    result["native"] = run(client, cwd=folder)
    if result["native"] != "4 1 65 3 5 -2 0":
        raise RuntimeError(result["native"])
    if sanitize:
        instrument(pkg, root, folder, WINDOW, "desktop.m", result["native"]+"\n",
                   apple_flags=["-framework", "AppKit"])
    print("PASS draw, click, key, resize, redraw, revoked draw and release", flush=True)
    exe = scenario(compiler, pkg, WINDOW, folder, 0)
    result["managed"], _ = sweep(exe, "")
    for mode in (1, 2, 3):
        exe = scenario(compiler, pkg, WINDOW, folder, mode)
        text = observe(exe, mode, output="ready" if mode == 1 else "", fatal="MEO .*buffer" if mode==2 else "")
        if "live windows 0" not in text:
            raise RuntimeError(text)
    print("PASS native window cleanup on task cancellation, bounds failure and shutdown", result["managed"], flush=True)
    if focused:
        path = root / "main.meo"
        put(path, path.read_text().replace("widget.exercise(0)", "widget.exercise(1)"))
    clean = work / "consumer"
    clean.mkdir()
    result.update(consume(compiler, pkg, clean, root, "16534", missing=True))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--suite", choices=["swift", "window", "focused"], required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--package-output", type=Path, help="new directory for the verified Swift package")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    if args.package_output and (not MAC or args.suite != "swift"):
        parser.error("--package-output requires the Mac Swift provider")
    if WINDOWS and args.sanitize:
        parser.error("sanitizers require a POSIX host")
    with tempfile.TemporaryDirectory(prefix="meo desktop ") as temp:
        start = time.monotonic()
        work = Path(temp).resolve()
        data = swift(compiler, work, args.sanitize, args.package_output) if args.suite == "swift" else window(
            compiler, work, args.sanitize, args.suite == "focused")
    put(args.report, json.dumps(dict(platform=sys.platform, compiler=digest(compiler), suite=args.suite,
                                     seconds=round(time.monotonic()-start, 3), sanitized=args.sanitize,
                                     result=data), indent=2) + "\n")


if __name__ == "__main__":
    main()
