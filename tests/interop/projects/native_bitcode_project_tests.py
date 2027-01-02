"""Compare native and offline-prepared providers in a relocated host package."""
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

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_bitcode_fixture import indexed_bitcode
from tests.interop.projects.native_delivery_tests import ROOT, run
from tests.interop.projects.native_project_tests import MAC, digest, indexed_archive, published, put
from tests.stdlib.packages.library_package_tests import pe_exports, elf_exports
from tests.support.test_support import build_windows_executable
from tests.stdlib.packages.package_independence_tests import package


STEP = "int bc_step(int value)"
CHAIN = "double bc_chain(double x, double y, double z)"
ROUND = "double bc_round(double x, double y, double z)"
FUNCTIONS = {
    "step": (STEP, STEP + " { return value + 1; }"),
    "chain": (CHAIN, ROUND + ";\n" + CHAIN + " { return bc_round(x, y, z); }"),
    "round": (ROUND, ROUND + " { return x * y + z; }"),
}
WINDOWS = os.name == "nt"
TARGET, TRIPLE = {"darwin": ("macos-arm64", "arm64-apple-macos11"),
                  "linux": ("linux-x86_64", "x86_64-unknown-linux-gnu"),
                  "win32": ("windows-x86_64", "x86_64-w64-windows-gnu")}[sys.platform]
FLAGS = ("--no-default-config", "-target", TRIPLE, "-std=c17", "-O0", "-ffp-contract=off", "-c")

ADDER = """
extern "C" c_int bc_step(c_int valueData);
extern "C" float64 bc_chain(float64 xValue, float64 yValue, float64 z);
public int64 checked(int64 baseValue) {
    int64 deltaValue = 0;
    unsafe { deltaValue = bc_step(8); }
    return baseValue + deltaValue;
}
public float64 sample(float64 xValue, float64 yValue, float64 z) {
    unsafe { return bc_chain(xValue, yValue, z); }
}
"""

BRIDGE = """
import adder;
export "C" int64 checked(int64 baseValue) { return adder.checked(baseValue); }
export "C" float64 sample(float64 xValue, float64 yValue, float64 z) {
    return adder.sample(xValue, yValue, z);
}
"""

# (1 + 2^-27) * (1 - 2^-27) rounds to 1.0 before adding -1.
# A contracted multiply-add would instead produce -2^-54.
APP = """module addapp;
import std.console { print };
import std.process { argumentCount };
import adder;
void main() {
    if (argumentCount() > 0) {
        print(adder.checked(9223372036854775807));
        return;
    }
    print(adder.checked(33));
    print(adder.sample(1.5, 2.0, 0.25) == 3.25);
    print(adder.sample(1.0000000074505806, 0.9999999925494194, -1.0) == 0.0);
    print(1.0 / adder.sample(-0.0, 1.0, -0.0) < 0.0);
}
"""
EXPECTED = "42\ntrue\ntrue\ntrue"

CLIENT = r"""#include "bridge.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
int main(void) {
    meo_context *ctx = NULL;
    int64_t total = 0;
    double d = 0.0;
    if (meo_p6_bridge_context_create(&ctx) != MEO_OK) return 1;
    int ok = meo_p6_bridge_checked(ctx, 33, &total) == MEO_OK && total == 42 &&
             meo_p6_bridge_sample(ctx, 1.5, 2.0, 0.25, &d) == MEO_OK && d == 3.25 &&
             meo_p6_bridge_sample(ctx, 1.0000000074505806, 0.9999999925494194, -1.0, &d) == MEO_OK &&
             d == 0.0 && !signbit(d) &&
             meo_p6_bridge_sample(ctx, -0.0, 1.0, -0.0, &d) == MEO_OK && d == 0.0 && signbit(d);
    total = 777;
    ok = ok && meo_p6_bridge_checked(ctx, INT64_MAX, &total) == MEO_FATAL && total == 777 &&
         meo_p6_bridge_checked(ctx, 33, &total) == MEO_FAILED && total == 777;
    if (meo_p6_bridge_context_destroy(ctx) != MEO_OK || !ok) return 2;
    puts("42\ntrue\ntrue\ntrue");
    return 0;
}
"""


def providers(compiler, root, env):
    """Publish the same single function and indexed pair with and without conversion."""
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    evidence = {}
    with tempfile.TemporaryDirectory(dir=root, prefix="author ") as directory:
        work = Path(directory)
        for name, (_, source) in FUNCTIONS.items():
            put(work / (name + ".c"), source + "\n")
            run(cc, *FLAGS, name + ".c", "-o", name + ".o", cwd=work, env=env)
            run(cc, *FLAGS, "-emit-llvm", name + ".c", "-o", name + ".bc", cwd=work, env=env)
        pair = indexed_bitcode([(name + ".bc", (work / (name + ".bc")).read_bytes(), ["bc_" + name])
                                for name in ("chain", "round")])
        if not MAC:
            pair = indexed_archive([(work / (name + ".bc")).read_bytes() for name in ("chain", "round")],
                                   [(b"bc_chain", 0), (b"bc_round", 1)])
        (work / "pair.a").write_bytes(pair)
        for group, names, source in (("step", ("step",), "step.bc"), ("pair", ("chain", "round"), "pair.a")):
            header = work / (group + ".h")
            put(header, "".join(FUNCTIONS[name][0] + ";\n" for name in names))
            native = root / "control" / group
            native.mkdir(parents=True)
            shutil.copyfile(header, native / "api.h")
            if MAC:
                run("/usr/bin/ar", "rcs", native / "library.a", *(name + ".o" for name in names), cwd=work, env=env)
            else:
                (native / "library.a").write_bytes(indexed_archive(
                    [(work / (name + ".o")).read_bytes() for name in names],
                    [(("bc_" + name).encode(), i) for i, name in enumerate(names)]))
            output = root / "prepared" / group
            output.parent.mkdir(exist_ok=True)
            exports = ["bc_" + name for name in names]
            stats = json.loads(run(sys.executable, "-B", ROOT / "scripts/prepare_bitcode.py",
                                   "--compiler", compiler, "--target", TARGET, "--input", source, "--header", header,
                                   "--output", output, *(arg for name in exports for arg in ("--export", name)),
                                   cwd=work, env=env))
            record = json.loads((output / "preparation.json").read_bytes())
            if (record["input"]["sha256"] != digest(work / source) or
                    (output / "api.h").read_bytes() != header.read_bytes() or
                    any(record["outputs"][file]["sha256"] != digest(output / file)
                        for file in ("library.a", "api.h")) or sorted(record["exports"]) != sorted(exports)):
                raise RuntimeError(("wrong preparation receipt", record))
            evidence[group] = dict(receipt=record, control=digest(native / "library.a"),
                                   **{k: stats[k] for k in ("elapsed_ms", "conversion_ms", "tool_bytes")})
    return evidence, pair


def create(compiler, root, vendor, env):
    project = root / "original"
    project.mkdir()
    run(compiler, "create", "cli", "addapp", cwd=project, env=env)
    app = project / "addapp"
    with (app / "meo.toml").open("a", encoding="utf8") as out:
        out.write('\n[dependencies]\nadder={path="../adder"}\n')
    put(app / "src/addapp/main.meo", APP)
    dep = package(project, "adder", ADDER)
    with (dep / "meo.toml").open("a", encoding="utf8") as out:
        out.write('[native]\nheaders=["step/api.h","pair/api.h"]\n'
                  'libraries=["step/library.a","pair/library.a"]\n')
    package(project, "bridge", BRIDGE, ["adder"])
    for group in ("step", "pair"):
        # Only deliver the native archive and header. No author receipt,
        # input bitcode or source file is needed by the consumer.
        (dep / group).mkdir()
        for name in ("library.a", "api.h"):
            shutil.copyfile(vendor / group / name, dep / group / name)
    return project.rename(root / ("relocated café " + vendor.name))


def exercise(compiler, root, project, env, pair):
    app = project / "addapp"
    disabled = dict(env, MEO_CLANG=str(root / "unavailable"))
    before = _snapshot(project)
    if (run(compiler, "check", cwd=app, env=disabled) or open_diagnostics(compiler, app, disabled)
            or _snapshot(project) != before):
        raise RuntimeError("analysis changed the project or needed a backend")
    for folder in (app, project / "bridge"):
        run(compiler, "update", cwd=folder, env=env)
    stage = Path(env["TMPDIR"])
    results = {}
    for mode in ("release", "debug", "library"):
        library = mode == "library"
        where = project / "bridge" if library else app
        args = [compiler, "build", "--locked", "--offline"] + (["--debug"] if mode == "debug" else [])

        def build():
            product = Path(run(*args, cwd=where, env=env))
            filename = "bridge.dll" if WINDOWS else "libbridge.dylib" if MAC else "libbridge.so"
            image = product / filename if library else product
            if MAC:
                exports = sorted(run("/usr/bin/nm", "-gjU", image, cwd=where).splitlines())
            elif library:
                exports = sorted("_" + name for name in (pe_exports if WINDOWS else elf_exports)(image))
            else:
                exports = []
            if (library and not exports) or any("meo_witness_" in sym for sym in exports):
                raise RuntimeError(("invalid final exports", exports))
            result = dict(image=digest(image), exports=exports)
            if library:
                if (any(sym.startswith("_bc_") for sym in exports) or
                        not {"_meo_p6_bridge_sample", "_meo_p6_bridge_checked"}.issubset(exports)):
                    raise RuntimeError(("incorrect bridge exports", exports))
                client = product / ("client.exe" if WINDOWS else "client")
                if WINDOWS:
                    build_windows_executable(compiler, client, [root / "client.c", image], root, include_dirs=[product])
                else:
                    run(compiler.parent / "llvm/bin/clang", "-I", product, root / "client.c", image,
                        f"-Wl,-rpath,{product}", "-o", client, cwd=root, env=env)
                result.update(output=run(client, cwd=product, env=env), header=digest(product / "bridge.h"),
                              overflow="MEO_FATAL then MEO_FAILED, output preserved")
            else:
                failure = subprocess.run([image, "overflow"], cwd=root, env=env,
                                         text=True, capture_output=True, timeout=30)
                if failure.returncode != 1 or failure.stdout or failure.stderr.strip() != "MEO integer arithmetic error":
                    raise RuntimeError(failure)
                result.update(output=run(image, cwd=root, env=env), overflow=failure.stderr.strip())
                if mode == "debug" and not image.with_suffix(".meodbg.json").is_file():
                    raise RuntimeError("missing source debug map")
                if mode == "debug" and MAC:
                    ids = run("/usr/bin/xcrun", "dwarfdump", "--uuid", image, str(image) + ".dSYM", cwd=where)
                    uuids = re.findall(r"UUID: ([\da-fA-F-]+) \(arm64\)", ids)
                    if len(uuids) != 2 or uuids[0] != uuids[1] or not image.with_suffix(".meodbg.json").is_file():
                        raise RuntimeError(("missing or stale debug information", ids))
                    result["uuid"] = uuids[0]
            if result["output"] != EXPECTED or any(stage.iterdir()):
                raise RuntimeError((result, list(stage.iterdir())))
            return result

        if mode == "release" and run(compiler, "run", cwd=where, env=env) != EXPECTED:
            raise RuntimeError("incorrect meo run output")
        first = build()
        results[mode] = first
        if pair is not None:
            saved = published(where)
            if first["image"] not in saved.values():
                raise RuntimeError(("missing prior product", mode, saved))
            preserved = "previous bundles preserved" if library else "previous executable preserved"
            provider = project / "adder/pair"
            header = provider / "api.h"
            cases = [(header, header.read_bytes().replace(b"double bc_chain", b"int bc_chain"),
                      ("conflicting types", "bc_chain", "api.h:1:")),
                     (provider / "library.a", pair, ("incompatible macOS static archive" if MAC else "incompatible",))]
            for path, bad, messages in cases:
                original = path.read_bytes()
                try:
                    path.write_bytes(bad)
                    files = set(project.rglob("*"))
                    rejection = subprocess.run(args, cwd=where, env=env, text=True, capture_output=True, timeout=120)
                    if (rejection.returncode != 1 or rejection.stdout or
                            any(s not in rejection.stderr for s in (*messages, preserved)) or
                            saved != published(where) or files != set(project.rglob("*")) or any(stage.iterdir())):
                        raise RuntimeError((mode, path, rejection))
                finally:
                    path.write_bytes(original)
            repaired = build()
            if repaired["exports"] != first["exports"]:
                raise RuntimeError("repair changed exports")
            first.update(preserved=saved, repaired=repaired["image"])
        print("PASS", project.name, mode, "floating-point, overflow and exports", flush=True)
    return results


def check(compiler, root):
    stage, empty = root / "staging", root / "empty"
    stage.mkdir()
    empty.mkdir()
    env = dict(os.environ, TMPDIR=str(stage), TEMP=str(stage), TMP=str(stage))
    for name in ("MEO_CLANG", "MEO_TRACE_NATIVE_BYTES", "SDKROOT"):
        env.pop(name, None)
    evidence, pair = providers(compiler, root, env)
    # Use only the installed compiler for package commands. Inspection and
    # the C client are independent, explicitly invoked test tools.
    env["PATH"] = str(empty)
    put(root / "client.c", CLIENT)
    control = exercise(compiler, root, create(compiler, root, root / "control", env), env, None)
    prepared = exercise(compiler, root, create(compiler, root, root / "prepared", env), env, pair)
    for mode, baseline in control.items():
        for key in ("exports", "output", "overflow", "header"):
            if baseline.get(key) != prepared[mode].get(key):
                raise RuntimeError(("prepared and control disagree", mode, key, baseline, prepared[mode]))
    return dict(compiler=digest(compiler), preparation=evidence, control=control, prepared=prepared)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo bitcode ") as scratch:
        result = check(args.compiler.resolve(strict=True), Path(scratch).resolve())
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")
