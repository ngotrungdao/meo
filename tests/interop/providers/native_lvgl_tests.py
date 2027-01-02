"""Verify the offline LVGL provider, a generated package and a separate Meo client."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

from tests.interop.bindings.native_author_tests import require
from tests.interop.projects.native_desktop import consumer, desktop
from tests.interop.bindings.native_generation_tests import ROOT, Project, put, run, tree, published

FIXTURE = ROOT / "tests/interop/providers/lvgl159"


from tests.interop.providers.lvgl159.recipe import prepare
from tests.interop.providers.lvgl159.vendor import build, extract, FLAGS, PIN, SANITIZE
from tests.support.test_support import build_windows_executable


def source(name):
    return (FIXTURE / name).read_text(encoding="utf8")


def frame(output, pending=False):
    tokens = output.split()
    require(tokens[:4] == ["P3", "320", "240", "255"] and (pending or tokens[-1] == "1"),
            (output[:60], output[-60:]))
    pixels = bytes(map(int, tokens[4:] if pending else tokens[4:-1]))
    require(len(pixels) == 320 * 240 * 3, "incomplete frame")

    def rgb(x, y):
        start = 3 * (320 * y + x)
        return pixels[start:start+3]

    require(rgb(0, 0) != rgb(130, 120) and
            len({rgb(x, y) for y in range(111, 129) for x in range(152, 168)}) > 2,
            "missing button or glyph")
    return pixels


def exercise(compiler, root, vendor, objects):
    p = Project(compiler, root, "widgets", "tree.h", "provider.c", source("api.meo"))
    choices = prepare(p, vendor, objects)
    report = p.inspect(choices)
    p.review(choices)
    image, rows = p.generate()
    require(set(rows) == set(choices) and rows["treeStart"]["events"] == choices["treeStart"]["events"]
            and len(rows["treeStart"]["exports"]) == 7, "event bridge drift")
    app, pixels = consumer(p, image, source("main.meo"), frame)
    run(compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + compiler.suffix)
    require(frame(run(debug, cwd=app)) == pixels, "debug pixels changed")
    before, artifacts = tree(p.out), published(app)
    original = p.pkg / "tree.a"
    original.write_bytes(b"invalid archive")
    p.generate(error="tree.a")
    shutil.copyfile(image / "tree.a", original)
    archive = app.parent / "widgets/tree.a"
    archive.write_bytes(b"invalid archive")
    failure = subprocess.run([compiler, "build"], cwd=app, capture_output=True, text=True, timeout=120)
    shutil.copyfile(original, archive)
    require(failure.returncode == 1 and "tree.a" in failure.stderr and "meo.toml:" in failure.stderr
            and "previous executable preserved" in failure.stderr, failure.stderr[:700])
    require(tree(p.out) == before and published(app) == artifacts, "rejection replaced a prior artifact")
    exe = app / "build" / ("consumer" + compiler.suffix)
    require(frame(run(exe, cwd=app)) == pixels, "lost prior release")
    print("PASS", report["target"], "two trees, copied click, stale ticket, release/debug and rollback", flush=True)
    return p, report, image, app, pixels, exe


ALLOCATION = """int64 initialize() {
    unsafe {
        own NativeCallback ownerData = new NativeCallback(ClicksStart, ClicksStop, ClicksDispatch);
        if (!ownerData.isOpen()) { return -1; }
        int64 keyValue = treeBuild();
        if (keyValue < 1 || treeLabel(keyValue, "0") != 1 || settle() < 1) { return -2; }
        return 1;
    }
}
void main() { print(initialize()); }
"""


def probes(p, image, vendor, objects, pixels, sanitize):
    root, compiler = p.root, p.compiler
    env = dict(os.environ)
    if sanitize:
        env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
    includes = [root, image, vendor]

    def link(name, sources, extra=()):
        exe = root / (name + compiler.suffix)
        flags = [*FLAGS, *extra]
        if os.name == "nt":
            build_windows_executable(compiler, exe, sources, root, includes, flags)
        else:
            run("/usr/bin/clang", *flags, *(SANITIZE if sanitize else []),
                *(x for path in includes for x in ("-I", path)), *sources, "-pthread", "-lm", "-o", exe,
                cwd=root)
        return exe

    archive = objects / "vendor.a"
    native = link("stages", [FIXTURE / "probe.c", archive])
    ledger = run(native, cwd=root, env=env)
    require(re.fullmatch(r"reuse=[1-9]\d* clicks=4 ready=[1-9]\d* acks=8 scratch=[1-9]\d* live=0", ledger), ledger)
    print("PASS", ledger, "ten partial stops, allocation failures and in-flush shutdown", flush=True)
    results = {"native": ledger}
    src = image / "src/widgets"
    declarations = (src / "bindings.meo").read_text().split("\n", 1)[1]
    api = (src / "api.meo").read_text().split("import std.console { readLine };", 1)[1].replace("public ", "")
    demo = source("main.meo").split("import widgets as ui;", 1)[1].replace("ui.", "")
    demo = demo.replace('argumentOr(0, "") == "desktop"', "false")
    for name, test in (("consumer", demo), ("interrupt", source("interrupt.meo")), ("allocation", ALLOCATION)):
        body = api
        if name == "interrupt":
            marker = "Delivery.generation = generation;"
            require(body.count(marker) == 1, "missing receiver")
            body = body.replace(marker, "checkpoint();\n    " + marker)
        put(root / "sample.meo", "import std.console { print, readLine };\n" + declarations + body + "\n" + test)
        run(compiler, "--emit-c", "--c-header", image / "bindings.h", root / "sample.meo", root / "program.c",
            cwd=root)
        units = [FIXTURE.parent / "allocation_probe.c", FIXTURE / "account.c", FIXTURE / "provider.c", archive]
        exe = link("probe_" + name, units, ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                                            "-DMEO_COUNT_ATTEMPTS", "-DMEO_ALLOCATION_PROBE_ENTRY=tree_main",
                                            "-DMEO_WORKERS=1", "-DISOLATE_PROBE"])

        def execute(*args, failed=False):
            r = subprocess.run([exe, *args], cwd=root, env=env, capture_output=True, text=True, timeout=25)
            peak = re.search(r"peak (\d+) final 0$", r.stderr, re.M)
            require(peak and "native live 0" in r.stderr and "Sanitizer" not in r.stderr and
                    "MEO still waiting" not in r.stderr and r.returncode == int(failed),
                    (name, args, r.returncode, r.stdout[-60:], r.stderr[:1200]))
            if failed:
                require("MEO " in r.stderr and "failed" in r.stderr, (args, r.stderr))
            return r, int(peak[1])

        r, peak = execute("count")
        metrics = dict(peak=peak, final=0, native_live=0)
        if name == "consumer":
            require(frame(r.stdout) == pixels, "instrumented pixels changed")
        elif name == "interrupt":
            require(r.stdout.strip() == "42", r.stdout)
        else:
            require(r.stdout.strip() == "1" and execute("channel")[0].stdout.strip() == "-1",
                    "failed subscription cleanup")
            sites = int(re.search(r"allocation attempts ([1-9]\d*)", r.stderr)[1])
            for site in range(1, sites + 1):
                for mode in ("once", "repeat"):
                    execute(str(site), mode, failed=True)
            metrics["sites_per_mode"] = sites
        print("PASS", name, metrics, flush=True)
        results[name] = metrics
    return results


def verify(args, root):
    compiler = args.compiler.resolve(strict=True)
    vendor, objects = root / "lvgl", root / "objects"
    extract(args.archive, vendor)
    count = build(compiler, vendor, objects)
    p, report, image, app, pixels, exe = exercise(compiler, root, vendor, objects)
    backend = desktop(exe, app, root, pixels, 320, 240, frame) if args.desktop else None
    if args.sanitize:
        objects = root / "instrumented"
        require(build(compiler, vendor, objects, True) == count, "vendor build changed")
    results = probes(p, image, vendor, objects, pixels, args.sanitize)
    if args.report:
        generated = [image / "bindings.c", image / "bindings.h", image / "src/widgets/bindings.meo",
                     root / "calls.h", root / "registry.h"]
        evidence = dict(target=report["target"], tools=report["tools"], files=tree(image),
                        generated_bytes={f.name: f.stat().st_size for f in generated},
                        probes=results, desktop=backend, rgb_sha256=hashlib.sha256(pixels).hexdigest(),
                        vendor_units=count, archive_sha256=PIN["input_sha256"], partial_stops=10,
                        sanitized=args.sanitize, leak_detection=args.sanitize and sys.platform == "linux")
        put(args.report, json.dumps(evidence, sort_keys=True, indent=2) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--if-available", action="store_true")
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    if args.if_available and not args.archive.exists():
        print("SKIP optional pinned LVGL archive")
        sys.exit(0)
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="tree bindings ") as folder:
        verify(args, Path(folder).resolve())
