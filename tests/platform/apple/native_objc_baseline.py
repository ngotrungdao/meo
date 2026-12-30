"""15.2F.A. Capture independent C and Apple arm64 Objective-C reference calls."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import csv
import hashlib
import json
import os
import platform
import re
import statistics
import subprocess
import tempfile
import time

from tests.interop.projects.native_delivery_tests import ROOT, WINDOWS, run
from tests.platform.apple.native_objc_project_tests import FIX as BADGE, LIB, FLAGS
from tests.interop.projects.native_project_tests import MAC, digest, put
from tests.stdlib.packages.library_package_tests import pe_exports, elf_exports

FIX = ROOT / "tests/platform/apple/objc152fa"
# Independent of any generated header or extracted ABI. Arguments exclude self and _cmd.
# NSString.length has no receiver-specific implementation guarantee, so inspect IR only.
SIGNATURES = {
    # key          LLVM result, arguments, runtime encoding without frame/argument offsets
    "create":     ("ptr", "i64", "@@:q"),
    "constant":   ("i32", "", "i@:"),
    "get":        ("i64", "", "q@:"),
    "set":        ("void", "i64", "v@:q"),
    "sum":        ("i64", "i32 i64", "q@:iq"),
    "flag":       ("i1", "i64", "B@:q"),
    "scale":      ("double", "float double", "d@:fd"),
    "byte":       ("i32", "ptr", "i@:r*"),
    "maybe":      ("ptr", "i1", "@@:B"),
    "copy":       ("ptr", "", "@@:"),
    "release":    ("void", "", "Vv@:"),
    "nil":        ("i64", "", None),
    "throwing":   ("i32", "i1", "i@:B"),
    "pair":       ("[2 x i64]", "", "{?=id}@:"),
    "large":      ("sret", "", "{?=qqq}@:"),
    "foundation": ("i64", "", None),
    "delegate":   ("void", "i64", None),
    "block":      ("void", "ptr", None),
    "appkit":     ("i1", "", None),
    "metal":      ("ptr", "i64 i64", None),
}


def line_number(name, token):
    matches = [i for i, line in enumerate((FIX / name).read_text().splitlines(), 1) if token in line]
    if len(matches) != 1:
        raise RuntimeError((name, token, matches))
    return f"{name}:{matches[0]}"


def matrix():
    plan = json.loads((FIX / "expectations.json").read_text())
    with (FIX / "selectors.tsv").open(newline="") as stream:
        rows = list(csv.DictReader(stream, delimiter="\t"))
    keys = [r["key"] for r in rows]
    if (len(keys) != len(set(keys)) or set(keys) != SIGNATURES.keys() | {
            "missing", "unavailable", "variadic", "consumed"} or
            [r["key"] for r in rows if r["group"] == "ordinary"] != plan["ordinary"]):
        raise RuntimeError(("selector coverage", keys))
    cases = {}
    for row in rows:
        key = row.pop("key")
        if (not all(row.values()) or row["route"] not in {"runtime", "generated", "manual", "reject"}
                or (row["route"] == "runtime" and row["contract"] != "value")):
            raise RuntimeError(row)
        if key in ("variadic", "consumed"):
            source = "reference.h"
            token = "- (int)total:(int)first, ...;" if key == "variadic" else (
                "- (void)take:(id __attribute__((ns_consumed)))value;")
            if row["selector"] not in token:
                raise RuntimeError(row)
        else:
            source = "deferred.m" if row["expected"].startswith("deferred-") else "reference.m"
            token = f"ref_{key}("
        cases[key] = dict(row, source=line_number(source, token))
    if (cases["variadic"]["expected"] != "variadic" or cases["consumed"]["expected"] != "consumed"
            or any(cases[k]["route"] != "reject" for k in (
                "variadic", "consumed", "nil", "missing", "unavailable"))):
        raise RuntimeError("unsafe operation in selector list")
    return plan, cases


def toolchain(compiler):
    if WINDOWS:
        cc = compiler.parent / "llvm/bin/clang.exe"
        target = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                  "--sysroot=" + str(compiler.parent / "mingw")]
        link = ["--ld-path=" + str(cc.parent / "ld.lld.exe"), "-rtlib=libgcc"]
    elif MAC:
        cc = Path("/usr/bin/clang")
        target = ["-arch", "arm64", "-mmacosx-version-min=11.0"]
        link = []
    else:
        cc = Path("/usr/bin/clang")
        target, link = ["-D_POSIX_C_SOURCE=200809L"], []
    return cc, target, link


def badge_size(folder, tools, apple):
    """Measure the public build separately, excluding the two diagnostic exports."""
    cc, target, link = tools
    shared = ["-shared"] if not MAC else ["-dynamiclib", "-install_name", "@loader_path/" + LIB]
    if WINDOWS:
        shared.append("-Wl,--out-implib,badge.lib")
    flags = [] if WINDOWS else ["-fPIC", "-fvisibility=hidden", "-pthread"]
    if apple:
        flags += ["-fobjc-arc", "-fobjc-arc-exceptions", "-fblocks", "-framework", "Foundation"]
    files = ["badge.c", "apple.m" if apple else "control.c"]
    binary = folder / LIB
    run(cc, *target, *FLAGS, *flags, "-O2", "-DBADGE_BUILD", *[BADGE / f for f in files],
        *shared, *link, "-o", binary, cwd=folder)
    if MAC:
        exports = {s[1:] for s in run("/usr/bin/nm", "-gjU", LIB, cwd=folder).splitlines()}
    else:
        exports = (pe_exports if WINDOWS else elf_exports)(binary)
    header = (BADGE / "badge.h").read_text().split("#ifdef BADGE_TESTING")[0]
    if len(exports) != 10 or exports != set(re.findall(r"^BADGE_API .*?(badge_\w+)\(", header, re.M)):
        raise RuntimeError(("public badge exports", exports))
    sizes = {}
    for name in files + ["badge.h", "badge_internal.h", "badge.meo"]:
        source = (BADGE / name).read_text(encoding="utf-8")
        sizes[name] = dict(lines=len(source.splitlines()), bytes=len(source.encode()))
    return dict(binary_bytes=binary.stat().st_size, exports=sorted(exports), source=sizes)


def execute(binary, env):
    """Measure this fresh child only. Reap on timeout and on accounting failure."""
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err, subprocess.Popen(
            [binary], cwd=binary.parent, stdout=out, stderr=err, env=env) as child:
        try:
            if WINDOWS:
                import ctypes as c
                child.wait(timeout=20)
                counters = (c.c_size_t * 10)()
                if not c.windll.psapi.GetProcessMemoryInfo(c.c_void_p(int(child._handle)),
                                                          counters, c.sizeof(counters)):
                    raise c.WinError()
                peak = counters[1]  # Two DWORDs precede PeakWorkingSetSize on x64.
            else:
                deadline = time.monotonic() + 20
                while True:
                    pid, status, usage = os.wait4(child.pid, os.WNOHANG)
                    if pid:
                        child.returncode = os.waitstatus_to_exitcode(status)
                        peak = usage.ru_maxrss * (1 if MAC else 1024)
                        break
                    if time.monotonic() >= deadline:
                        raise subprocess.TimeoutExpired(str(binary), 20)
                    time.sleep(0.002)
        finally:
            if child.returncode is None:
                child.kill()
                child.wait()
        out.seek(0)
        err.seek(0)
        stdout, stderr = out.read().decode(), err.read().decode()
        if child.returncode or stderr or peak <= 0:
            raise RuntimeError((binary, child.returncode, stdout, stderr, peak))
        if not WINDOWS and not MAC:
            stdout, marker, kib = stdout.rpartition("peak_kib=")
            if not marker or int(kib) <= 0:
                raise RuntimeError("missing Linux VmHWM")
            peak = int(kib) * 1024
        return stdout, peak


def verify(stdout, plan, cases, apple, badge):
    lines = stdout.splitlines()
    data = dict(line.split("=", 1) for line in lines)
    if len(data) != len(lines):
        raise RuntimeError("repeated output field")
    expected = {k: v["expected"] for k, v in cases.items() if v["source"].startswith("reference.m")
                and k != "unavailable" and (apple or k != "foundation")}
    expected.update(plan["failures"], calls=str(plan["repeated_calls"]), total=str(plan["expected_total"]))
    for name, value in plan["layout"].items():
        if isinstance(value, list):
            expected["layout." + name] = ",".join(map(str, value))
        else:
            expected[name] = str(value)
    encodings = {}
    if badge:
        expected = {k: expected[k] for k in ("calls", "total", "get")}
    elif apple:
        for key, (_, _, encoding) in SIGNATURES.items():
            if encoding:
                selector = cases[key]["selector"]
                actual = data.pop("encoding." + selector)
                if re.sub(r"\d+", "", actual) != encoding:
                    raise RuntimeError(("encoding", selector, actual, encoding))
                encodings[selector] = actual
    times = {key: int(data.pop(key)) for key in ("cold_ns", "repeated_ns")}
    if data != expected or times["repeated_ns"] <= 0 or any(t < 0 or t > 20_000_000_000 for t in times.values()):
        raise RuntimeError(("unexpected control", data.items() ^ expected.items(), times))
    return times, dict(values=data, encodings=encodings)


def check_ir(ir, name, signatures, cases):
    """Check each message at its call site, including hidden arguments and indirect results."""
    for key, body in re.findall(r"^define [^\n]*@ref_(\w+)\(.*?\{[ \t]*\n(.*?)^}", ir, re.M | re.S):
        if key not in SIGNATURES:
            continue
        result, args, _ = SIGNATURES[key]
        # Apple Clang emits selector-specific stubs. The second pointer slot is
        # populated by the stub, not a precedent for passing undef to objc_msgSend.
        entry = '@"objc_msgSend$' + cases[key]["selector"] + '"'
        hidden = ["ptr", "ptr"]
        if key == "release":
            entry, hidden = "@objc_release", ["ptr"]
        line = next((s.strip() for s in body.splitlines() if entry + "(" in s), None)
        if not line:
            raise RuntimeError(("unexpected lowering, review required", key, body))
        before, tail = line.split(entry + "(", 1)
        params = tail.rsplit(")", 1)[0].split(", ")
        if result == "sret":
            if "sret(%struct.MEORange) align 8" not in params.pop(0):
                raise RuntimeError((key, line))
            result = "void"
        if (key in signatures or not before.rstrip().endswith(" " + result)
                or (result == "i1" and "zeroext i1" not in before)
                or (args == "i1" and "zeroext" not in params[-1])
                or [p.split()[0] for p in params] != [*hidden, *args.split()]):
            raise RuntimeError((name, key, result, args, line))
        signatures[key] = line


def inspect_apple(folder, cc, flags, cases, plan):
    signatures, failures = {}, {}
    for name in ["reference.m", "deferred.m"]:
        run(cc, *flags, "-O0", "-S", "-emit-llvm", FIX / name, "-o", "probe.ll", cwd=folder)
        ir = (folder / "probe.ll").read_text()
        triple = re.search(r'target triple = "([^"]+)"', ir)[1]
        if triple.replace("macosx", "macos") != plan["target"] + ".0.0":
            raise RuntimeError(("target", triple))
        check_ir(ir, name, signatures, cases)
    if signatures.keys() != SIGNATURES.keys():
        raise RuntimeError(("missing reference calls", signatures.keys() ^ SIGNATURES.keys()))
    for macro, key, reason in [("UNAVAILABLE", "unavailable", cases["unavailable"]["expected"]),
                               ("SIGNATURE", "mismatch", "incompatible")]:
        p = subprocess.run([cc, *flags, "-fsyntax-only", "-DTEST_" + macro, FIX / "reference.m"],
                           cwd=folder, capture_output=True, text=True, timeout=90)
        first = next((s for s in p.stderr.splitlines() if "error:" in s), "")
        source = line_number("reference.m", f"ref_{key}(")
        if not p.returncode or source + ":" not in first or reason not in first:
            raise RuntimeError((macro, source, p.stderr))
        failures[key] = first[first.index(source):]
    return dict(target=triple, signatures=signatures, rejection=failures)


def controls(folder, tools, source, sanitize, plan, cases):
    cc, target, link = tools
    flags = [*target, *FLAGS, "-ffp-contract=off"]
    apple = source.name == "reference.m"
    badge = source.name == "badge_client.c"
    report = {}
    if badge:
        flags += ["-I", BADGE]
        link = [*link, "badge.lib" if WINDOWS else LIB]
        if not WINDOWS and not MAC:
            link.append("-Wl,-rpath,$ORIGIN")
    elif apple:
        flags += ["-fno-objc-arc", "-fobjc-exceptions", "-fblocks"]
        link = [*link, "-framework", "Foundation"]
        report.update(inspect_apple(folder, cc, flags, cases, plan))
    binary = folder / ("test.exe" if WINDOWS else "test")
    obj = folder / "test.o"

    def sample(env=None):
        stdout, peak = execute(binary, env)
        times, observations = verify(stdout, plan, cases, apple, badge)
        if observations != report.setdefault("observed", observations):
            raise RuntimeError("inconsistent results across builds")
        return dict(times, peak_bytes=peak, binary_bytes=binary.stat().st_size)

    for mode in ("-O0", "-O2"):
        samples = []
        for _ in range(plan["samples_per_mode"]):
            start = time.perf_counter_ns()
            run(cc, *flags, mode, "-c", source, "-o", obj, cwd=folder)
            compiled = time.perf_counter_ns()
            run(cc, *target, obj, *link, "-o", binary, cwd=folder)
            linked = time.perf_counter_ns()
            samples.append(dict(sample(), compile_ns=compiled - start, link_ns=linked - compiled))
            if apple:
                libraries = run("/usr/bin/otool", "-L", binary.name, cwd=folder)
                report["runtime"] = next(s.strip() for s in libraries.splitlines() if "libobjc." in s)
                loads = run("/usr/bin/otool", "-l", binary.name, cwd=folder)
                if re.findall(r"^\s+minos\s+(\S+)", loads, re.M) != ["11.0"]:
                    raise RuntimeError("unexpected deployment floor")
            obj.unlink()
            binary.unlink()
        report[mode] = dict(samples=samples, median={
            k: statistics.median(row[k] for row in samples) for k in samples[0]})
    if sanitize:
        run(cc, *flags, "-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
            "-fno-omit-frame-pointer", source, *link, "-o", binary, cwd=folder)
        sample(dict(os.environ, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"))
        report["sanitizers"] = "ASan, UBSan" if MAC else "ASan, UBSan, LSan"
    print("PASS", source.name, "expected results and both profiles", flush=True)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if WINDOWS and args.sanitize:
        parser.error("sanitizer configuration requires POSIX")
    plan, cases = matrix()
    compiler = args.compiler.resolve(strict=True)
    tools = toolchain(compiler)
    result = dict(system=platform.system(), release=platform.release(), machine=platform.machine(),
                  compiler=digest(compiler), clang=run(tools[0], "--version", cwd=ROOT).splitlines()[0],
                  inputs={f.name: hashlib.sha256(f.read_text().encode()).hexdigest()
                          for f in sorted(FIX.iterdir()) if f.is_file()},
                  cases=cases, expectations=plan)
    if MAC:
        result.update(sdk=run("/usr/bin/xcrun", "--sdk", "macosx", "--show-sdk-version", cwd=ROOT),
                      macos=run("/usr/bin/sw_vers", "-productVersion", cwd=ROOT),
                      build=run("/usr/bin/sw_vers", "-buildVersion", cwd=ROOT))
    for kind in (["control", "objective-c"] if MAC else ["control"]):
        with tempfile.TemporaryDirectory(prefix="meo reference ") as tmp:
            folder = Path(tmp).resolve()
            apple = kind == "objective-c"
            badge = badge_size(folder, tools, apple)
            badge["client"] = controls(folder, tools, FIX / "badge_client.c", args.sanitize, plan, cases)
            source = FIX / ("reference.m" if apple else "control.c")
            result[kind] = dict(badge=badge, **controls(folder, tools, source, args.sanitize, plan, cases))
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
