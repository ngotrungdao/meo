"""15.2F.C. Independent author and offline consumer tests for reviewed bindings."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
from copy import deepcopy
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from unittest.mock import patch

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_delivery_tests import ROOT, TOOL, WINDOWS, run
from tests.platform.apple.native_objc_dispatch_tests import MAC, checked, incompatible
from tests.interop.projects.native_project_tests import digest, published, put

from objc import bindings, inventory
from objc.bindings import LIB

FIX = ROOT / "tests/platform/apple/objc152fc"
DIRECT = {"value", "setValue:", "defaultValue", "matchesNumber:", "add:to:", "scale:by:"}
EXPECTED = "21\n21\n41\n42\n1\n0\n3.25\n-4\n0"


def review(data):
    inv = data["inventory"]
    rows = inv["declarations"]
    methods = [r for r in rows if "receiver" in r]
    names = {m["name"]: m for m in methods}
    category = next(r for r in rows if r["kind"] == "ObjCCategoryDecl")
    interface = next(r for r in rows if r["name"] == "DemoButton")
    if (len(methods) != 16 or len(data["decisions"]) != 16 or
            {m["name"] for m in methods if not m["blockers"]} != DIRECT or
            category["owner"] != "DemoButton" or category["protocols"] != ["ButtonListener"]
            or interface["superclass"] != "NSObject" or not names["total:"]["variadic"]
            or not any(r.get("forward") and r["name"] == "DeferredButton" for r in rows)
            or not any(r["kind"] == "ObjCPropertyDecl" and "nonatomic" in r["modifiers"] for r in rows)
            or not all(names[n]["implicit"] for n in ("value", "setValue:"))
            or names["adopt:"]["parameters"][0]["attributes"][0]["kind"] != "NSConsumedAttr"
            or names["token"]["attributes"][0]["kind"] != "NSReturnsRetainedAttr"
            or "Nullable" not in names["token"]["result"]["spelling"]
            or names["obsolete"]["attributes"][0]["kind"] != "UnavailableAttr"
            or "15.0" not in names["later"]["attributes"][0]["spelling"]
            or len({r["suggested"] for r in methods}) != len(methods)
            or {r["receiver"] for r in methods if r["name"] == "while"} != {"class", "instance"}
            or names["add:to:"]["suggested"] == names["add:with:"]["suggested"]
            or "first/profile.h" not in inv["inputs"] or "second/profile.h" in inv["inputs"]):
        raise RuntimeError(("unexpected declarations", [(m["name"], m["blockers"]) for m in methods]))
    for decision in data["decisions"]:
        row = rows[decision["id"]]
        if row["name"] in DIRECT:
            decision.update(action="bind", reason="Sealed synchronous scalar operation on the entry thread")
        else:
            decision.update(action="exclude", reason=", ".join(row["blockers"]))
    return data


def generate(compiler, root, work, dest, failures):
    work.mkdir()

    def tool(*args, error=None):
        return run(sys.executable, "-B", TOOL, "--compiler", compiler, "--root", root,
                   *args, cwd=work, error=error)

    def inspect(name):
        out = work / (name + ".json")
        tool("inspect-objc", "config.json", out)
        return json.loads(out.read_bytes())

    decisions = work / "signed.json"
    signed = review(inspect("draft"))
    put(decisions, json.dumps(signed))
    cmd = ["generate-objc", "config.json", dest, "--review", decisions]
    if not MAC:
        if failures:
            tool(*cmd, error="--portable-control")
        cmd.append("--portable-control")
    start = time.perf_counter_ns()
    tool(*cmd)
    elapsed = (time.perf_counter_ns() - start) // 1_000_000
    pointer = json.loads((dest / "current.json").read_bytes())
    image = dest / pointer["image"]
    authored = image / "author"
    if json.loads((authored / "review.json").read_bytes()) != signed:
        raise RuntimeError("published review changed")
    sources = dict(meo_line=image / "buttons/src/buttons/bindings.meo", header_line=image / "buttons/bindings.h",
                   native_line=authored / "bindings.m")
    mapping = json.loads((authored / "map.json").read_bytes())
    if len(mapping) != len(DIRECT):
        raise RuntimeError("missing generated operation")
    for name, entry in mapping.items():
        row = signed["inventory"]["declarations"][entry["id"]]
        if row["span"] != entry["source"] or row["name"] not in DIRECT:
            raise RuntimeError(("bad provenance", entry))
        for field, file in sources.items():
            if name + "(" not in file.read_text().splitlines()[entry[field] - 1]:
                raise RuntimeError(("wrong generated location", file, entry))
    if (image / "buttons/src/buttons/main.meo").read_bytes() != (root / "buttons.meo").read_bytes():
        raise RuntimeError("handwritten Meo wrapper changed")
    if failures:
        before = _snapshot(dest)
        del before[dest]
        for label, message in (("missing", "duplicate Objective-C decision"), ("contract", "adapter contract"),
                               ("target", "stale Objective-C"), ("collision", "ambiguous binding"),
                               ("keyword", "non-keyword"), ("unsafe", "requires a sealed interface")):
            bad = deepcopy(signed)
            direct = [d for d in bad["decisions"] if d["action"] == "bind"]
            if label == "missing":
                bad["decisions"].pop()
            elif label == "target":
                bad["inventory"]["profile"]["target"] = "x86_64"
            elif label == "contract":
                direct[1]["contract"]["parameters"][0]["retention"] = "escape"
            elif label == "collision":
                direct[0]["binding"] = direct[1]["binding"]
            elif label == "keyword":
                direct[1]["binding"] = "while"
            else:
                bad["decisions"][0]["action"] = "bind"
            put(decisions, json.dumps(bad))
            tool(*cmd, error=message)
        put(decisions, json.dumps(signed))
        extra = root / "extra.h"
        original = extra.read_text()
        try:
            put(extra, original.replace("ns_returns_retained", "ns_returns_not_retained"))
            tool(*cmd, error="stale Objective-C")
            put(extra, original + "\n#error bad_header\n")
            tool(*cmd, error="bad_header")
            put(extra, original + "\n@interface DemoButton (Duplicate)\n- (int)value;\n@end\n")
            conflict = inspect("conflict")["inventory"]["declarations"]
            copies = [m for m in conflict if m.get("receiver") and m["name"] == "value"]
            if len(copies) != 2 or any("conflicting" not in str(m["blockers"]) for m in copies):
                raise RuntimeError("conflicting method escaped review")
        finally:
            put(extra, original)
        provider = root / ("button.m" if MAC else "control.c")
        old = provider.read_bytes()
        try:
            provider.write_bytes(old + b"\n#error author_compile_failure\n")
            put(decisions, json.dumps(review(inspect("bad-provider"))))
            tool(*cmd, error="author_compile_failure")
        finally:
            provider.write_bytes(old)
            put(decisions, json.dumps(signed))
        interrupted(dest)
        after = _snapshot(dest)
        del after[dest]
        if after != before:
            raise RuntimeError("failed generation changed published files or left scratch")
        print("PASS rejected reviews, conflicts, stale annotations, bad inputs, cancellation and rollback", flush=True)
    return image, elapsed


def interrupted(dest):
    # Force failures before and after the directory rename. No fault switch in the author tool.
    class Profile:
        spec = {"module": "buttons"}
        profile = {"mode": "test"}

    def partial(profile, report, signed, work, image):
        image.mkdir()
        (image / "broken").write_bytes(b"partial")
        raise OSError("partial output")

    def ready(profile, report, signed, work, image):
        image.mkdir()

    for function, failure in [(partial, OSError), (ready, KeyboardInterrupt)]:
        with patch.object(bindings, "generate", function), patch.object(os, "replace", side_effect=KeyboardInterrupt):
            try:
                bindings.commit(Profile(), {}, {}, dest)
            except failure:
                continue
            raise RuntimeError("interrupted publication succeeded")

    children = []

    def cancel(child, *args, **options):
        children.append(child)
        raise KeyboardInterrupt

    with patch.object(subprocess.Popen, "communicate", cancel):
        try:
            inventory.run(dest, [sys.executable, "-B", "-c", "pass"])
        except KeyboardInterrupt:
            pass
    if len(children) != 1 or children[0].returncode is None or not children[0].stdin.closed:
        raise RuntimeError("unreaped author process or open input pipe")


def profile_generation(compiler, root, dest, signed):
    """Time three matching generations separately from provider and consumer builds."""
    samples = []
    for _ in range(3):
        phases = {}
        def timed(cwd, cmd):
            if cmd[0] == compiler:
                key = "project_" + cmd[1]
            else:
                key = "provider" if "-DMB_BUILD" in cmd else "link_check"
            start = time.perf_counter_ns()
            result = inventory.run(cwd, cmd)
            phases[key] = (time.perf_counter_ns() - start) // 1000
            return result

        args = argparse.Namespace(compiler=compiler, root=root, config="config.json", output=dest,
                                  review=signed, action="generate-objc", portable_control=not MAC)
        with patch.object(bindings, "run", timed):
            start = time.perf_counter_ns()
            bindings.execute(args, None)
            elapsed = (time.perf_counter_ns() - start) // 1000
        if set(phases) != {"provider", "link_check", "project_create", "project_build"}:
            raise RuntimeError(phases)
        samples.append(dict(phases, generation=elapsed - sum(phases.values()), total=elapsed))
    return samples


def ledger(compiler, pkg, root, folder, sanitize):
    folder.mkdir()
    shutil.copyfile(pkg / LIB, folder / LIB)
    src = pkg / "src/buttons"
    source = "\n".join((src / name).read_text() for name in ("main.meo", "bindings.meo"))
    put(folder / "test.meo", source.replace("module buttons;", "").replace("public ", "") +
        "\nvoid main() { if (exercise(false) != 0) { throw StopButton(); } }\n")
    run(compiler, "--emit-c", "--c-header", pkg / "bindings.h", "--native-lib", folder / LIB,
        "test.meo", "program.c", cwd=folder)
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"]
    exe = folder / ("count" + compiler.suffix)
    if WINDOWS:
        from tests.support.test_support import build_windows_executable
        build_windows_executable(compiler, exe, [FIX / "probe.c", folder / LIB], folder,
                                 include_dirs=[folder, pkg, FIX.parent], extra_flags=flags)
    else:
        link = [LIB] if MAC else [LIB, "-Wl,-rpath,$ORIGIN"]
        run("/usr/bin/clang", "-std=c99", "-I", folder, "-I", pkg, "-I", FIX.parent, *flags,
            FIX / "probe.c", *link, "-pthread", "-lm", "-o", exe, cwd=folder)
    if sanitize:
        native = [root / "control.c"]
        if MAC:
            native = ["-arch", "arm64", "-mmacosx-version-min=11.0", "-fno-objc-arc",
                      "-fobjc-exceptions", "-fblocks", "-I", inventory.SUPPORT, "-I", root,
                      "-I", root / "first", "-DMEO_TWEAK=3", root / "button.m",
                      inventory.SUPPORT / "dispatch.m", pkg.parent / "author/bindings.m",
                      "-framework", "Foundation"]
        run("/usr/bin/clang", "-std=c17", "-I", pkg, "-DMB_BUILD", "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all", "-fno-omit-frame-pointer", FIX / "client.c", *native,
            "-o", "sanitized", cwd=folder)
        checked([folder / "sanitized"], folder,
                dict(os.environ, ASAN_OPTIONS="detect_leaks=0" if MAC else "detect_leaks=1"), "")

    def observe(*args):
        p = subprocess.run([exe, *args], cwd=folder, capture_output=True, text=True, timeout=20)
        allocation = r"MEO (object allocation|string allocation|exception storage|out of memory|native .*allocation)"
        if (p.stdout or not re.search(r"^peak \d+ final 0$", p.stderr, re.M)
                or "native balance 0" not in p.stderr or p.returncode != (1 if len(args) == 2 else 0)
                or (p.returncode and not re.search(allocation, p.stderr))):
            raise RuntimeError(p)
        return p.stderr
    normal = observe("count")
    sites = int(re.search(r"^allocation attempts (\d+)$", normal, re.M)[1])
    if not 0 < sites <= 64:
        raise RuntimeError(("unexpected sites", sites))
    for i in range(1, sites + 1):
        observe(str(i), "repeat")
    print("PASS", sites, "managed allocation failures, zero live bytes and native sessions", flush=True)
    return dict(sites=sites, final_bytes=0, native_balance=0)


def consume(compiler, pkg, work, fixture=FIX, expected=EXPECTED, missing=False):
    run(compiler, "create", "cli", "addapp", cwd=work)
    app = work / "addapp"
    shutil.copytree(pkg, work / pkg.name)
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write(f'\n[dependencies]\n{pkg.name}={{path="../{pkg.name}"}}\n')
    shutil.copyfile(fixture / "main.meo", app / "src/addapp/main.meo")
    provider = work / pkg.name / LIB
    raw = provider.read_bytes()
    provider.unlink()
    isolated = work.parent / "analysis"
    isolated.mkdir()
    analysis = shutil.copy2(compiler, isolated / compiler.name)
    shutil.copytree(compiler.parent / "stdlib", isolated / "stdlib")
    quiet = dict(os.environ, PATH=str(isolated), MEO_CLANG=str(isolated / "missing"))
    before = _snapshot(work)
    if (run(analysis, "check", cwd=app, env=quiet) or open_diagnostics(analysis, app, quiet)
            or _snapshot(work) != before):
        raise RuntimeError("read-only analysis failed")
    provider.write_bytes(raw)
    run(compiler, "update", cwd=app)
    offline = work.rename(work.parent / "relocated consumer")
    app, provider = offline / "addapp", offline / pkg.name / LIB
    stage = work.parent / "stage"
    stage.mkdir()
    empty = work.parent / "empty-path"
    empty.mkdir()
    env = dict(os.environ, PATH=str(empty), TMPDIR=str(stage), TMP=str(stage), TEMP=str(stage))
    env.pop("MEO_CLANG", None)
    results = {}
    for mode, opts in (("release", []), ("debug", ["--debug"])):
        command = [compiler, "build", "--locked", "--offline", *opts]
        exe = Path(run(*command, cwd=app, env=env))
        shutil.copyfile(provider, exe.parent / LIB)
        runtime = dict(env)
        if not MAC and not WINDOWS:
            runtime["LD_LIBRARY_PATH"] = str(exe.parent)
        if MAC:
            deps = run("/usr/bin/otool", "-L", exe, cwd=app)
            if "@loader_path/" + LIB not in deps or "Foundation.framework" in deps or "libobjc." in deps:
                raise RuntimeError(deps)
        output = checked([exe], offline, runtime, expected)
        if mode == "release":
            checked([compiler, "run"], app, runtime, expected)
        saved = published(app)
        if missing:
            provider.unlink()
            try:
                p = subprocess.run(command, env=env, cwd=app, capture_output=True, text=True, timeout=90)
                if (p.returncode != 1 or p.stdout or "previous executable preserved" not in p.stderr
                        or published(app) != saved or any(stage.iterdir())):
                    raise RuntimeError(p)
                checked([exe], offline, runtime, expected)
            finally:
                provider.write_bytes(raw)
        provider.write_bytes(incompatible(raw))
        try:
            p = subprocess.run(command, env=env, cwd=app, capture_output=True, text=True, timeout=90)
            if (p.returncode != 1 or p.stdout or "incompatible" not in p.stderr
                    or "previous executable preserved" not in p.stderr
                    or published(app) != saved or any(stage.iterdir())):
                raise RuntimeError(p)
            checked([exe], offline, runtime, expected)
        finally:
            provider.write_bytes(raw)
        repaired = Path(run(*command, cwd=app, env=env))
        checked([repaired], offline, runtime, expected)
        if any(stage.iterdir()):
            raise RuntimeError("repair left scratch files")
        results[mode] = dict(output=output, preserved=saved, repaired=digest(repaired))
        print("PASS", mode, "clean offline consumer, read-only analysis, rollback and repair", flush=True)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if WINDOWS and args.sanitize:
        parser.error("sanitizers require POSIX")
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo objc generation ") as folder:
        work = Path(folder).resolve()
        root = work / "author"
        shutil.copytree(FIX, root)
        dest = work / "outputs"
        first, a = generate(compiler, root, work / "one", dest, True)
        relocated = root.rename(work / "moved author")
        second, b = generate(compiler, relocated, work / "two", dest, False)

        def hashes(image):
            return {f.relative_to(image).as_posix(): digest(f) for f in image.rglob("*")
                    if f.is_file() and f.name != LIB}
        if first == second or hashes(first) != hashes(second) or any(dest.glob(".stage-*")):
            raise RuntimeError("unstable generated artifacts or incomplete staging")
        print("PASS stable relocated inventory, map, native and Meo sources", flush=True)
        pkg = second / "buttons"
        data = json.loads((second / "author/review.json").read_bytes())
        result = dict(compiler=digest(compiler), profile=data["inventory"]["profile"],
                      declarations=len(data["inventory"]["declarations"]), generation_ms=[a, b],
                      decisions=[dict(selector=data["inventory"]["declarations"][d["id"]]["name"],
                                      action=d["action"], binding=d["binding"]) for d in data["decisions"]],
                      hashes=hashes(second), library=digest(pkg / LIB))
        result["profile_us"] = profile_generation(compiler, relocated, work / "profile", work / "two/signed.json")
        print("PASS isolated generation and build measurements", result["profile_us"], flush=True)
        result["ledger"] = ledger(compiler, pkg, relocated, work / "ledger", args.sanitize)
        if args.sanitize:
            result["sanitizers"] = "ASan, UBSan" if MAC else "ASan, UBSan, LSan"
        clean = work / "consumer"
        clean.mkdir()
        result.update(consume(compiler, pkg, clean))
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")


if __name__ == "__main__":
    main()
