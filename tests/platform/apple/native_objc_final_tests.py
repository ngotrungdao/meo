"""15.2F.F-I. Reviewed native operations and extracted offline consumers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from copy import deepcopy
import json
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

from tests.interop.projects.native_delivery_tests import ROOT, TOOL, WINDOWS, run
from tests.platform.apple.native_objc_binding_tests import LIB, MAC, consume, digest, put, inventory
from tests.platform.apple.native_objc_ownership_tests import compile_client, instrument
from tests.platform.apple import native_objc_baseline as baseline
from tests.platform.apple.native_objc_binding_tests import profile_generation
from tests.stdlib.packages.library_package_tests import elf_exports, pe_exports

BLOCK = ROOT / "tests/platform/apple/objc152ff"
FRAME = ROOT / "tests/platform/apple/objc152fh"
ORDINARY = ROOT / "tests/platform/apple/objc152fi"
FIELDS = ("captures freed bridge_copies bridge_releases starts stops done pool_entries pool_exits "
          "provider_copies provider_releases failed_posts full closed reentry reserved providers destroyed").split()


def author(compiler, root, work, negative=False):
    def command(*args, error=None):
        run(sys.executable, "-B", TOOL, "--compiler", compiler, "--root", root, *args, cwd=work, error=error)
    draft, review, dest = work / "draft.json", work / "review.json", work / "out"
    command("inspect-objc", "config.json", draft)
    signed = json.loads(draft.read_bytes())
    rows = signed["inventory"]["declarations"]
    for d in signed["decisions"]:
        row = rows[d["id"]]
        d.update(action="exclude" if row["blockers"] else "bind",
                 reason=", ".join(row["blockers"]) or "verified fixed ABI, lifetime and thread contract")
    put(review, json.dumps(signed))
    args = ["generate-objc", "config.json", dest, "--review", review]
    if not MAC:
        args.append("--portable-control")
    command(*args)
    pointer = dest / "current.json"
    saved = pointer.read_bytes()
    pkg = dest / json.loads(saved)["image"] / signed["inventory"]["settings"]["module"]
    if negative:
        snapshot = {f: digest(f) for f in pkg.rglob("*") if f.is_file()}
        for key, val, error in (("cancel", "release", "disarm"), ("last_use", "unknown", "unverified block"), ("kind", "any", "unsupported block"),
                                ("response", "managed", "native integer reply")):
            spec = json.loads((root / "config.json").read_bytes())
            spec["blocks"]["Feed"]["reply:" if key == "response" else "newFeed:"][key] = val
            put(root / "bad.json", json.dumps(spec))
            command("inspect-objc", "bad.json", work / "bad.json", error=error)
        src = root / "source.h"
        original = src.read_text()
        put(src, original.replace(")(long))block", ")(double))block"))
        command("inspect-objc", "config.json", work / "bad.json", error="unsupported block signature")
        put(src, original.replace("__attribute__((objc_subclassing_restricted))", ""))
        command("inspect-objc", "config.json", work / "bad.json", error="sealed NSObject")
        put(src, original)
        changed = deepcopy(signed)
        changed["decisions"][0]["contract"]["block"]["reentry"] = True
        put(review, json.dumps(changed))
        command(*args, error="changed parameter")
        if (pointer.read_bytes() != saved or list(dest.glob(".stage-*")) or
                snapshot != {f: digest(f) for f in pkg.rglob("*") if f.is_file()}):
            raise RuntimeError("failed generation changed active package")
    return pkg, signed


def probe(compiler, pkg, fix, folder, extra_source=None):
    module = pkg / "src" / pkg.name
    src = "\n".join((module / n).read_text() for n in ("main.meo", "bindings.meo"))
    put(folder / "test.meo", src.replace(f"module {pkg.name};", "").replace("public ", "") +
        "\n" + (extra_source if extra_source is not None else (fix / "probe.meo").read_text()))
    run(compiler, "--emit-c", "--c-header", pkg / "bindings.h", "--native-lib", folder / LIB,
        "test.meo", "program.c", cwd=folder)
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"]
    if sys.platform == "linux":
        # Expose pthread_condattr_setclock before the probe includes its first system header.
        flags.append("-D_POSIX_C_SOURCE=200809L")
    return compile_client(compiler, pkg, folder, "probe", flags, fix)


def observe(exe, mode, *args, output="", fatal=""):
    p = subprocess.run([exe, *args], cwd=exe.parent, text=True, capture_output=True,
                       env=dict(os.environ, MEO_BF=str(mode)), timeout=25)
    if (p.returncode != int(bool(fatal)) or not re.search(r"^peak \d+ final 0$", p.stderr, re.M)
            or not re.search(fatal, p.stderr) or output is not None and p.stdout.strip() != output):
        raise RuntimeError(p)
    return p.stderr


def sweep(exe, output):
    normal = observe(exe, 0, "count", output=output)
    sites = int(re.search(r"^allocation attempts (\d+)$", normal, re.M)[1])
    if not 0 < sites <= 80:
        raise RuntimeError(normal)
    for i in range(1, sites + 1):
        observe(exe, 0, str(i), "repeat", output=None,
                fatal=r"MEO (object allocation|string allocation|exception storage|weak handle acquisition failed|out of memory|.*allocation|.*capacity|.*registration failed|.*reservation failed)")
    return dict(sites=sites, final_bytes=0, peak=int(re.search(r"peak (\d+) final", normal)[1])), normal


def blocks(compiler, work, sanitize):
    root = work / "author"
    shutil.copytree(BLOCK, root)
    dev = work / "instrumented"
    dev.mkdir()
    spec = json.loads((root / "config.json").read_bytes())
    put(root / "audit.json", json.dumps(dict(spec, defines={"BF_TEST": 1}, support="audit.h")))
    (root / "config.json").replace(root / "clean.json")
    (root / "audit.json").replace(root / "config.json")
    pkg, _ = author(compiler, root, dev, True)
    shutil.copyfile(pkg / LIB, dev / LIB)
    client = compile_client(compiler, pkg, dev, "client", fixture=BLOCK)
    p = subprocess.run([client], cwd=dev, text=True, capture_output=True, timeout=20)
    if p.returncode or p.stderr:
        raise RuntimeError(p)
    if sanitize:
        instrument(pkg, root, dev, BLOCK, "source.m", p.stdout, extra=["-DBF_TEST"])
    result = dict(native=dict(zip(FIELDS, map(int, p.stdout.split()))))
    print("PASS native block lifetimes, held worker, rejection, full and closed", result, flush=True)
    exe = probe(compiler, pkg, BLOCK, dev)
    managed, normal = sweep(exe, "9\n-7\n2\n3\n4")
    def counts(text):
        return dict(zip(FIELDS, map(int, re.search(r"^ledger ([\d ]+)$", text, re.M)[1].split())))
    result.update(managed=managed, normal=counts(normal), exits={})
    if result["normal"]["full"] != 1 or result["normal"]["starts"] != 2:
        raise RuntimeError(result)
    for mode, case in enumerate(("isolate", "dispatch", "full_cancel", "fatal", "shutdown"), 1):
        data = counts(observe(exe, mode, output="entered" if mode == 2 else "",
                              fatal="MEO .*buffer" if mode == 4 else ""))
        if data["done"] != 1 or data["full"] != 1:
            raise RuntimeError((mode, data))
        result["exits"][case] = data
    print("PASS actual callback queue, isolate, throw, cancel, shutdown and allocation ledger", managed, flush=True)
    (root / "clean.json").replace(root / "config.json")
    pkg, signed = author(compiler, root, work)
    result["distribution"] = distribution(compiler, pkg, signed)
    clean = work / "consumer"
    clean.mkdir()
    result.update(consume(compiler, pkg, clean, BLOCK, "9\n-7\n2\n3\n4\n42"))
    return result


def distribution(compiler, pkg, signed):
    binary = pkg / LIB
    files = {f.relative_to(pkg).as_posix(): f for f in pkg.rglob("*") if f.is_file()}
    if set(files) != {"bindings.h", "support.h", LIB, "meo.toml",
                      f"src/{pkg.name}/bindings.meo", f"src/{pkg.name}/main.meo"}:
        raise RuntimeError(("unexpected consumer files", list(files)))
    expected = set(re.findall(r"^MB_API .*?\b(mb_\w+)\(", (pkg / "bindings.h").read_text(), re.M))
    if MAC:
        symbols = {s[1:] for s in run("/usr/bin/nm", "-gjU", LIB, cwd=pkg).splitlines()}
        loads = run("/usr/bin/otool", "-l", LIB, cwd=pkg)
        if re.findall(r"^\s+minos\s+(\S+)", loads, re.M) != ["11.0"]:
            raise RuntimeError("unexpected SDK floor")
        deps = [s.strip().split(" (")[0] for s in run("/usr/bin/otool", "-L", LIB, cwd=pkg).splitlines()[1:]]
        if deps[0] != "@loader_path/" + LIB or any(not s.startswith(("/usr/lib/", "/System/Library/")) for s in deps[1:]):
            raise RuntimeError(deps)
    elif WINDOWS:
        symbols = pe_exports(binary)
        imports = run(compiler.parent / "llvm/bin/llvm-readobj.exe", "--coff-imports", LIB, cwd=pkg)
        deps = re.findall(r"^\s+Name: (.*)", imports, re.M)
    else:
        symbols = elf_exports(binary)
        deps = re.findall(r"\(NEEDED\).*?\[(.*?)\]", run("readelf", "-d", LIB, cwd=pkg))
    if not MAC and any(re.search(r"objc|Foundation|AppKit|Metal", s, re.I) for s in deps):
        raise RuntimeError(("Apple library in portable control", deps))
    if not expected or symbols != expected or not deps:
        raise RuntimeError(("wrong exported names or dependencies", expected, symbols, deps))
    if any(marker in f.read_bytes() for f in files.values() for marker in
           (b"Xcode.app/", b"/private/tmp/", b"bf_count", b"mf_status", b"__asan_", b"__ubsan_")):
        raise RuntimeError("private or instrumented files in release")
    generated = pkg.parent / "author/bindings.m"
    return dict(exports=sorted(symbols), dependencies=deps, hashes={k: digest(v) for k,v in sorted(files.items())},
                bytes=sum(p.stat().st_size for p in files.values()), generated_bytes=generated.stat().st_size,
                provider_bytes=(pkg / LIB).stat().st_size, profile=signed["inventory"]["profile"])


def frameworks(compiler, work, sanitize):
    root = work / "author"
    shutil.copytree(FRAME, root)
    result = {"route": "Apple SDK" if MAC else "portable CPU", "cpu": 1120}
    if MAC:
        cc = "/usr/bin/clang"
        flags = ["-arch", "arm64", "-mmacosx-version-min=11.0", "-fno-objc-arc", "-fobjc-exceptions",
                 "-fblocks", "-ffp-contract=off", "-std=c17", "-O2", "-I", root, "-I", inventory.SUPPORT]
        frameworks = ["-framework", "Foundation", "-framework", "AppKit", "-framework", "Metal"]
        run(cc, *flags, root / "reference.m", *frameworks, "-o", "reference", cwd=work)
        ref = run(work / "reference", cwd=work)
        print("reference", ref, flush=True)
        result["reference"] = dict(line.split("=", 1) for line in ref.splitlines())
        if ("foundation=1120" not in ref or "appkit=1234" not in ref or "metal=1120" not in ref):
            raise RuntimeError(("framework or hardware gate", ref))
    pkg, signed = author(compiler, root, work)
    result["distribution"] = distribution(compiler, pkg, signed)
    if MAC:
        unit = pkg.parent / "author/bindings.m"
        more = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"] if sanitize else []
        run(cc, *flags, *more, "-I", pkg, "-DMB_BUILD", "-DMF_AUDIT", root / "client.m",
            root / "desktop.m", inventory.SUPPORT / "dispatch.m", unit, *frameworks, "-o", "audit", cwd=work)
        p = subprocess.run([work / "audit"], cwd=work, text=True, capture_output=True, timeout=20,
                           env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        if p.returncode or "completed=2 cancelled=1 flights=0 buffers=0" not in p.stdout or re.search(
                r"Sanitizer|runtime error|autoreleased with no pool", p.stderr):
            raise RuntimeError(p)
        result["hardware"] = p.stdout.strip()
        print("PASS", result["hardware"], flush=True)
        run(cc, *flags, root / "reference.m", *frameworks, "-framework", "MeoMissingFramework",
            "-o", "bad", cwd=work, error="MeoMissingFramework")
    folder = work / "ledger"
    folder.mkdir()
    shutil.copyfile(pkg / LIB, folder / LIB)
    exe = probe(compiler, pkg, FRAME, folder)
    expected = "1120\n1234\n1120\n0"
    result["ledger"] = observe(exe, 0, "count", output=expected).strip().splitlines()[-2:]
    clean = work / "consumer"
    clean.mkdir()
    result.update(consume(compiler, pkg, clean, FRAME, expected, missing=True))
    return result


def metrics(samples):
    return dict(samples=samples, median={k: statistics.median(r[k] for r in samples) for k in samples[0]})


def candidate(folder, pkg, tools, plan, sanitize):
    cc, target, ld = tools
    flags = [*target, *baseline.FLAGS, "-ffp-contract=off", "-I", baseline.FIX, "-I", pkg]
    shutil.copyfile(pkg / LIB, folder / LIB)
    link = [*ld, LIB]
    if not WINDOWS and not MAC:
        link.append("-Wl,-rpath,$ORIGIN")
    binary = folder / ("ordinary.exe" if WINDOWS else "ordinary")
    obj = folder / "candidate.o"
    def observe_one(env=None):
        stdout, peak = baseline.execute(binary, env)
        values = {k: int(v) for k,v in (line.split("=") for line in stdout.splitlines())}
        if values.pop("calls") != plan["repeated_calls"] or values.pop("total") != plan["expected_total"]:
            raise RuntimeError(values)
        return dict(values, peak_bytes=peak, binary_bytes=binary.stat().st_size)
    report = {}
    for opt in ("-O0", "-O2"):
        samples = []
        for _ in range(plan["samples_per_mode"]):
            start = time.perf_counter_ns()
            run(cc, *flags, opt, "-c", ORDINARY / "client.c", "-o", obj, cwd=folder)
            compiled = time.perf_counter_ns()
            run(cc, *target, obj, *link, "-o", binary, cwd=folder)
            linked = time.perf_counter_ns()
            samples.append(dict(observe_one(), compile_ns=compiled-start, link_ns=linked-compiled))
            obj.unlink()
            binary.unlink()
        report[opt] = metrics(samples)
    if sanitize:
        run(cc, *flags, "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            ORDINARY / "client.c", *link, "-o", binary, cwd=folder)
        observe_one(dict(os.environ, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"))
    return report


def reference_cost(folder, tools, plan):
    """Supplement the frozen oracle without changing its input, driver or timings."""
    cc, target, link = tools
    src = "reference.m" if MAC else "control.c"
    sample = folder / src
    source = (baseline.FIX / src).read_text()
    if source.count('#include "runner.h"') != 1:
        raise RuntimeError("reference driver changed")
    put(sample, source.replace('#include "runner.h"', '#include "conversions.h"'))
    flags = [*target, "-std=c17", "-ffp-contract=off", "-I", baseline.FIX, "-I", ORDINARY]
    if MAC:
        flags.extend(["-fno-objc-arc", "-fobjc-exceptions", "-fblocks"])
        link = ["-framework", "Foundation"]
    binary = folder / ("cost.exe" if WINDOWS else "cost")
    data = {}
    for mode in ("-O0", "-O2"):
        run(cc, *flags, mode, sample, *link, "-o", binary, cwd=folder)
        rows = []
        for _ in range(plan["samples_per_mode"]):
            stdout, _ = baseline.execute(binary, None)
            values = {k: int(v) for k, v in (line.split("=") for line in stdout.splitlines())}
            rows.append({k: values[k] for k in ("conversions_ns", "copy_ns")})
        data[mode] = metrics(rows)
    return data


def review_budget(data, limits):
    alerts = []
    for opt in ("-O0", "-O2"):
        c = data["candidate"][opt]["median"]
        for kind in ("reference", "badge"):
            b = data[kind][opt]["median"]
            for stage in ("compile", "link"):
                delta = c[stage+"_ns"] - b[stage+"_ns"]
                if (delta > limits["compile_link_each_additional_ms"] * 1000000 and
                        c[stage+"_ns"] > limits["compile_link_each_ratio"] * b[stage+"_ns"]):
                    alerts.append([kind, opt, stage])
            if (c["repeated_ns"] > b["repeated_ns"] * limits["repeated_ratio"] and
                    c["repeated_ns"] - b["repeated_ns"] >
                    limits["repeated_additional_ns_per_call"] * data["calls"]):
                alerts.append([kind, opt, "dispatch"])
            for key, budget in (("peak_bytes","peak_additional_bytes"), ("binary_bytes","binary_additional_bytes"),
                                ("cold_ns","cold_additional_ns")):
                if c[key] - b[key] > limits[budget]:
                    alerts.append([kind,opt,key])
    return alerts


def ordinary_ledger(tools, pkg, root, folder, sanitize):
    cc, target, ld = tools
    unit = pkg.parent / "author/bindings.m"
    flags = [*target, "-std=c17", "-ffp-contract=off", "-I", pkg, "-I", root, "-I", baseline.FIX,
             "-I", inventory.SUPPORT, "-DMB_BUILD", "-DMI_CHECK", "-include", ORDINARY / "audit.h"]
    if sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]
    sources = ["-x", "c", unit]
    if MAC:
        put(root / "instrumented.m", '#include "vendor.m"\n'
            'int mi_objects(void) { return created == 2 && destroyed == 2; }\n')
        sources = ["-fno-objc-arc", "-fobjc-exceptions", "-fblocks", root / "instrumented.m",
                   inventory.SUPPORT / "dispatch.m", unit, "-framework", "Foundation"]
    exe = folder / ("native.exe" if WINDOWS else "native")
    run(cc, *flags, *ld, ORDINARY / "client.c", *sources, "-o", exe, cwd=folder)
    stdout = run(exe, cwd=folder, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"))
    fields = ("owners", "retired", "releases", "pools", "drained")
    values = re.search(r"^ledger=([\d,]+)$", stdout, re.M)[1].split(",")
    return dict(zip(fields, map(int, values)), created=2, destroyed=2)


def ordinary(compiler, work, sanitize):
    root = work / "author"
    shutil.copytree(ORDINARY, root)
    plan, cases = baseline.matrix()
    # Use the exact native class from the frozen reference. Leave its
    # independent driver, main, assertions and instrumentation out of the package.
    original = (baseline.FIX / "reference.m").read_text()
    vendor, sep, _ = original.partition("typedef MEOReference *MEOProbeHandle;")
    if not sep or vendor.count("@implementation") != 1 or "ref_" in vendor:
        raise RuntimeError("reference boundary changed")
    put(root / "vendor.m", vendor)
    for path in ("reference.h", "types.h"):
        shutil.copyfile(baseline.FIX / path, root / path)
    pkg, signed = author(compiler, root, work)
    rows = signed["inventory"]["declarations"]
    bound = [rows[d["id"]]["name"] for d in signed["decisions"] if d["action"] == "bind"]
    if set(bound + ["release"]) != {cases[k]["selector"] for k in plan["ordinary"]}:
        raise RuntimeError([(r["name"],r["blockers"]) for r in rows if "receiver" in r])
    report = dict(distribution=distribution(compiler, pkg, signed), selectors=bound + ["release"],
                  limits=plan["future_review_thresholds"], comparisons=[])
    folder = work / "ledger"
    folder.mkdir()
    shutil.copyfile(pkg / LIB, folder / LIB)
    report["managed"], _ = sweep(probe(compiler, pkg, ORDINARY, folder), "")
    report["generation_us"] = profile_generation(compiler, root, work / "profile", work / "review.json")
    tools = baseline.toolchain(compiler)
    report["native"] = ordinary_ledger(tools, pkg, root, folder, sanitize)
    if statistics.median(s["generation"] for s in report["generation_us"]) > (
            1000 * report["limits"]["generation_ms_for_frozen_input"]):
        report["retry_us"] = profile_generation(compiler, root, work / "retry", work / "review.json")
    for i in range(2):
        bench = work / f"bench{i}"
        bench.mkdir()
        baseline.badge_size(bench, tools, MAC)
        measured = dict(calls=plan["repeated_calls"])
        for name, file in (("reference", "reference.m" if MAC else "control.c"), ("badge", "badge_client.c")):
            measured[name] = baseline.controls(bench, tools, baseline.FIX / file, sanitize and not i, plan, cases)
        measured["reference_cost"] = reference_cost(bench, tools, plan)
        measured["candidate"] = candidate(bench, pkg, tools, plan, sanitize and not i)
        measured["review"] = review_budget(measured, report["limits"])
        report["comparisons"].append(measured)
        print("PASS matched fresh processes", measured["review"],
              measured["candidate"]["-O2"]["median"], flush=True)
        if not measured["review"]:
            break
    clean = work / "consumer"
    clean.mkdir()
    report.update(consume(compiler, pkg, clean, ORDINARY, "41"))
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--suite", choices=["blocks", "frameworks", "ordinary"], required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo final objc ") as temp:
        work = Path(temp).resolve()
        data = globals()[args.suite](compiler, work, args.sanitize)
    if args.report:
        put(args.report, json.dumps(dict(host=sys.platform, compiler=digest(compiler), suite=args.suite,
                                         sanitized=args.sanitize, result=data), indent=2) + "\n")


if __name__ == "__main__":
    main()
