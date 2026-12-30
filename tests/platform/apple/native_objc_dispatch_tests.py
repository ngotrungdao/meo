"""15.2F.B. Exercise private typed dispatch from C and an offline Meo package."""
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
import tempfile

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_delivery_tests import ROOT, WINDOWS, run
from tests.interop.projects.native_project_tests import MAC, digest, published, put
from tests.platform.apple.native_objc_baseline import FIX as BASE, FLAGS, SIGNATURES, controls, matrix, toolchain
from tests.platform.apple.native_objc_project_tests import incompatible
from tests.stdlib.packages.library_package_tests import pe_exports, elf_exports

FIX = ROOT / "tests/platform/apple/objc152fb"
SUPPORT = ROOT / "scripts/objc"
LIB = "trial.dll" if WINDOWS else "libtrial.dylib" if MAC else "libtrial.so"
OPERATIONS = ["constant", "get", "set", "sum", "flag", "scale"]


def review():
    plan, cases = matrix()
    requests = re.findall(r'\{"([^"]+)", (MD_CLASS_METHOD|MD_INSTANCE), (\w+), MD_FIXED_SCALAR\}',
                          (FIX / "trial.c").read_text())
    reviewed = [k for k, v in cases.items() if v["route"] == "runtime"]
    if reviewed != OPERATIONS or len(requests) != len(reviewed):
        raise RuntimeError(("unexpected direct operations", reviewed, requests))
    for key, (selector, kind, _) in zip(reviewed, requests):
        row = cases[key]
        if selector != row["selector"] or row["receiver"] != (
                "+MEOReference" if kind == "MD_CLASS_METHOD" else "-MEOReference"):
            raise RuntimeError(("unreviewed request", key, row))
    return plan, cases


def prepare_apple(folder, cases):
    # Use the identical sealed implementation, excluding all oracle callers and main.
    before, separator, _ = (BASE / "reference.m").read_text().partition("typedef MEOReference *MEOProbeHandle;")
    if not separator or before.count("@implementation") != 1 or "ref_" in before:
        raise RuntimeError("recheck the sealed fixture boundary")
    put(folder / "subject.inc", before)
    # Two closed, reviewed test cases only. No arbitrary header or selector input.
    arms = []
    for op, key, name, contract in ((6, "maybe", "maybe:", "borrow"),
                                    (7, "throwing", "checkedValue:", "caught")):
        v = cases[key]
        if (v["selector"], v["contract"], v["route"], v["receiver"]) != (
                name, contract, "generated", "-MEOReference"):
            raise RuntimeError(("guard needs review", v))
        expression = f'[object {v["selector"]}flag]'
        if contract == "borrow":
            statements = (f"MEOReference *borrow = {expression};\n"
                          "                next.present = borrow != nil;\n"
                          "                next.integer = borrow == object;")
        else:
            statements = f"next.integer = {expression};\n                next.present = 1;"
        arms.append(f"case {op}: {{\n                {statements}\n                break;\n            }}")
    put(folder / "guarded.inc", (FIX / "guarded.in").read_text().replace(
        "    /* CASES */", "\n            ".join(arms)))


def checked(cmd, cwd, env, expected):
    p = subprocess.run(cmd, cwd=cwd, env=env, timeout=40, capture_output=True, text=True)
    # The packaged macOS driver re-signs its temporary image on meo run.
    signed = (MAC and cmd[1:] == ["run"] and re.fullmatch(
        r"/(?:private/)?tmp/meo-macos-[^/\n]+/executable: replacing existing signature\n", p.stderr))
    if p.returncode or (p.stderr and not signed) or p.stdout.strip() != expected:
        raise RuntimeError((cmd, p.returncode, p.stderr, p.stdout, expected))
    return p.stdout.strip()


def ledger(compiler, folder, env, link):
    source = (FIX / "trial.meo").read_text().replace("module trial;", "").replace("public ", "")
    put(folder / "measure.meo", source + "\nvoid main() { if (exercise(false) != 0) { throw TrialStop(); } }\n")
    run(compiler, "--emit-c", "--c-header", FIX / "trial.h", "--native-lib", folder / LIB,
        "measure.meo", "program.c", cwd=folder, env=env)
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"]
    exe = folder / ("owners" + compiler.suffix)
    if WINDOWS:
        from tests.support.test_support import build_windows_executable
        build_windows_executable(compiler, exe, [FIX / "probe.c", *link], folder,
                                 include_dirs=[folder, FIX.parent], extra_flags=flags)
    else:
        run("/usr/bin/clang", "-std=c99", "-I", folder, "-I", FIX.parent, *flags,
            FIX / "probe.c", *link, "-pthread", "-lm", "-o", exe, cwd=folder, env=env)

    def observe(*args):
        p = subprocess.run([exe, *args], cwd=folder, env=env, timeout=20, text=True, capture_output=True)
        if (p.stdout or not re.search(r"^peak \d+ final 0$", p.stderr, re.M)
                or "native balance 0" not in p.stderr or p.returncode not in (0, 1)
                or (p.returncode and not re.search(
                    r"MEO (object allocation|string allocation|exception storage|out of memory|native .*allocation)",
                    p.stderr))):
            raise RuntimeError(p)
        return p

    normal = observe("count")
    match = re.search(r"^allocation attempts (\d+)$", normal.stderr, re.M)
    if normal.returncode or not match or not 0 < int(match[1]) <= 64:
        raise RuntimeError(normal)
    exits = [observe(str(i), "repeat").returncode for i in range(1, int(match[1]) + 1)]
    print("PASS", len(exits), "managed allocation sites, zero live bytes, balanced native resources", flush=True)
    return dict(sites=len(exits), exits=exits, final_bytes=0, native_mask=0)


def dispatch_ir(folder, cc, flags):
    """Compare the six actual send prototypes with the independent reference ABI."""
    run(cc, *flags, "-O0", "-S", "-emit-llvm", SUPPORT / "dispatch.m", "-o", "dispatch.ll", cwd=folder)
    lines = [s.strip() for s in (folder / "dispatch.ll").read_text().splitlines()
             if "@objc_msgSend(" in s and not s.startswith("declare ")]
    expected = {(SIGNATURES[key][0], SIGNATURES[key][1]): key for key in OPERATIONS}
    observed = {}
    for line in lines:
        before, tail = line.split("@objc_msgSend(")
        types = [arg.split()[0] for arg in tail.split(")", 1)[0].split(", ")]
        result = before.split()[-1]
        key = expected.get((result, " ".join(types[2:])))
        if (not key or key in observed or types[:2] != ["ptr", "ptr"]
                or (result == "i1" and "zeroext" not in before)):
            raise RuntimeError(("unexpected dispatch signature", line))
        observed[key] = line
    if set(observed) != set(OPERATIONS):
        raise RuntimeError(("missing typed dispatch", lines))
    return observed


def author(compiler, folder, env, expected, cases, sanitize):
    cc, target, linker = toolchain(compiler)
    flags = [*target, *FLAGS, "-ffp-contract=off", "-I", SUPPORT, "-I", BASE, "-I", folder]
    source = [FIX / "trial.c"]
    if WINDOWS:
        shared = ["-shared", "-Wl,--out-implib,trial.lib"]
        link = ["trial.lib"]
    elif MAC:
        prepare_apple(folder, cases)
        flags += ["-fvisibility=hidden", "-fno-objc-arc", "-fobjc-exceptions", "-fblocks"]
        source = ["-x", "objective-c", *source, SUPPORT / "dispatch.m", "-framework", "Foundation"]
        shared, link = ["-dynamiclib", "-install_name", "@loader_path/" + LIB], [LIB]
    else:
        flags += ["-pthread", "-fPIC", "-fvisibility=hidden"]
        shared, link = ["-shared", "-Wl,-soname," + LIB], [LIB, "-Wl,-rpath,$ORIGIN"]
    record = {"dispatch_ir": dispatch_ir(folder, cc, flags)} if MAC else {}
    for mode in ("-O0", "-O2"):
        run(cc, *flags, mode, "-DTRIAL_BUILD", *source, *shared, *linker, "-o", LIB, cwd=folder, env=env)
        binary = folder / LIB
        if MAC:
            exports = {s[1:] for s in run("/usr/bin/nm", "-gjU", LIB, cwd=folder).splitlines()}
            imports = run("/usr/bin/nm", "-ju", LIB, cwd=folder).splitlines()
            required = {"_objc_lookUpClass", "_sel_registerName", "_method_getTypeEncoding",
                        "_class_getInstanceMethod", "_class_getClassMethod", "_objc_msgSend"}
            if not required.issubset(imports):
                raise RuntimeError(("missing runtime imports", required.difference(imports)))
            record["runtime_imports"] = sorted(required)
        else:
            exports = (pe_exports if WINDOWS else elf_exports)(binary)
            if any(s in binary.read_bytes() for s in (b"objc_msgSend", b"libobjc", b"Foundation.framework")):
                raise RuntimeError("Apple references in C control")
        if exports != {"trial_start", "trial_open", "trial_close", "trial_status", "trial_call", "trial_live"}:
            raise RuntimeError(("unexpected exports", exports))
        record["exports"] = sorted(exports)
        client = folder / ("client" + compiler.suffix)
        run(cc, *target, *FLAGS, mode, FIX / "client.c", *link, *linker, "-o", client, cwd=folder, env=env)
        record[mode] = checked([client], folder, env, expected)
    if sanitize:
        run(cc, *flags, "-O1", "-DTRIAL_BUILD", "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", FIX / "client.c", *source,
            "-o", "checked", cwd=folder, env=env)
        checked([folder / "checked"], folder, dict(env, ASAN_OPTIONS="detect_leaks=0" if MAC else
                "detect_leaks=1"), expected)
        record["sanitizers"] = "ASan, UBSan" if MAC else "ASan, UBSan, LSan"
    print("PASS independent C client, rejections, thread confinement, rollback and retry", flush=True)
    record["ledger"] = ledger(compiler, folder, env, link)
    return record


def project(compiler, root, env, expected, cases, sanitize):
    stage = root / "staging"
    stage.mkdir()
    env.update(TMPDIR=str(stage), TEMP=str(stage), TMP=str(stage))
    src = root / "original"
    src.mkdir()
    run(compiler, "create", "cli", "addapp", cwd=src, env=env)
    app, pkg = src / "addapp", src / "trial"
    (pkg / "src/trial").mkdir(parents=True)
    manifest = app / "meo.toml"
    put(manifest, manifest.read_text() + '\n[dependencies]\ntrial={path="../trial"}\n')
    put(pkg / "meo.toml", '[package]\nname="trial"\nkind="library"\n[native]\n'
        f'headers=["trial.h"]\nlibraries=["{LIB}"]\n')
    shutil.copyfile(FIX / "trial.meo", pkg / "src/trial/main.meo")
    shutil.copyfile(FIX / "main.meo", app / "src/addapp/main.meo")
    shutil.copyfile(FIX / "trial.h", pkg / "trial.h")
    with tempfile.TemporaryDirectory(dir=root, prefix="author ") as scratch:
        record = author(compiler, Path(scratch), env, expected, cases, sanitize)
        image = (Path(scratch) / LIB).read_bytes()

    isolated = root / "analysis"
    isolated.mkdir()
    analysis = shutil.copy2(compiler, isolated / compiler.name)
    shutil.copytree(compiler.parent / "stdlib", isolated / "stdlib")
    quiet = dict(env, PATH=str(isolated), MEO_CLANG=str(root / "absent"))
    before = _snapshot(src)
    message = run(analysis, "check", cwd=app, env=quiet)
    problems = open_diagnostics(analysis, app, quiet)
    if message or problems or before != _snapshot(src):
        raise RuntimeError(("analysis changed the project", message, problems))
    print("PASS read-only check and LSP without provider or Clang", flush=True)
    (pkg / LIB).write_bytes(image)
    run(compiler, "update", cwd=app, env=env)
    relocated = src.rename(root / "offline caf\u00e9")
    app, lib = relocated / "addapp", relocated / "trial" / LIB
    record["provider"] = digest(lib)
    for mode, options in (("release", []), ("debug", ["--debug"])):
        command = [compiler, "build", "--locked", "--offline", *options]
        product = Path(run(*command, cwd=app, env=env))
        shutil.copyfile(lib, product.parent / LIB)
        runtime = dict(env)
        if not MAC and not WINDOWS:
            runtime["LD_LIBRARY_PATH"] = str(product.parent)
        if MAC:
            deps = run("/usr/bin/otool", "-L", product, cwd=root, env=env)
            if "@loader_path/" + LIB not in deps or any(s in deps for s in ("Foundation.framework", "libobjc.")):
                raise RuntimeError(deps)
        if any(s in product.read_bytes() for s in (b"objc_msgSend", b"sel_registerName", b"matchesNumber:")):
            raise RuntimeError("unexpected Objective-C dependency in application")
        output = checked([product], root, runtime, expected)
        if mode == "release":
            checked([compiler, "run"], app, runtime, expected)
        saved = published(app)
        if mode == "debug" and "debug/addapp.meodbg.json" not in saved:
            raise RuntimeError("missing debug map")
        lib.write_bytes(incompatible(image))
        try:
            rejection = subprocess.run(command, cwd=app, env=env, text=True, capture_output=True, timeout=90)
            reason = next((s for s in rejection.stderr.splitlines() if "incompatible" in s), None)
            if (rejection.returncode != 1 or rejection.stdout or not reason or
                    "previous executable preserved" not in rejection.stderr or
                    published(app) != saved or any(stage.iterdir())):
                raise RuntimeError((rejection, list(stage.iterdir())))
            checked([product], root, runtime, expected)
        finally:
            lib.write_bytes(image)
        repaired = Path(run(*command, cwd=app, env=env))
        checked([repaired], root, runtime, expected)
        if any(stage.iterdir()):
            raise RuntimeError("stale staging after repair")
        record[mode] = dict(output=output, rejection=reason.replace(str(root), "<root>"),
                            preserved=saved, repaired=digest(repaired))
        print("PASS", mode, "offline consumer, imports, rejection, preservation and repair", flush=True)
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if args.sanitize and WINDOWS:
        parser.error("sanitizer configuration requires POSIX")
    compiler = args.compiler.resolve(strict=True)
    plan, cases = review()
    env = dict(os.environ)
    for key in ("MEO_CLANG", "SDKROOT", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH"):
        env.pop(key, None)
    with tempfile.TemporaryDirectory(prefix="meo reference ") as temp:
        origin = BASE / ("reference.m" if MAC else "control.c")
        oracle = controls(Path(temp).resolve(), toolchain(compiler), origin, False, plan, cases)
    values = oracle["observed"]["values"]
    expected = "\n".join([values[k] for k in OPERATIONS[:4]] + values["flag"].split(",") +
                         [values["scale"], "1", "0", values["throwing"], "0", "0"])
    with tempfile.TemporaryDirectory(prefix="meo dispatch ") as temp:
        report = project(compiler, Path(temp).resolve(), env, expected, cases, args.sanitize)
    report.update(compiler=digest(compiler), oracle=origin.name, operations=OPERATIONS,
                  reference=oracle["observed"], profile=oracle.get("target", "portable C"))
    if args.report:
        put(args.report, json.dumps(report, indent=2) + "\n")


if __name__ == "__main__":
    main()
