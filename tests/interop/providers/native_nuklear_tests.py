"""Build an offline Nuklear package, its Meo client and the native lifetime probe."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile

from tests.interop.bindings.native_author_tests import require
from tests.interop.projects.native_desktop import consumer, desktop
from tests.interop.bindings.native_generation_tests import Project, ROOT, published, put, run, tree

FIXTURE = ROOT / "meow/tests/integration/graphics/nuklear158"


from meow.tests.integration.graphics.nuklear158.generate import FEATURES, prepare
from tests.support.test_support import build_windows_executable


def source(name):
    return (FIXTURE / name).read_text(encoding="utf8")


def frame(output, pending=False):
    tokens = output.split()
    require(tokens[:4] == ["P3", "280", "150", "255"] and (pending or tokens[-1] == "1"),
            (output[:80], output[-80:]))
    pixels = bytes(map(int, tokens[4:] if pending else tokens[4:-1]))
    require(len(pixels) == 280 * 150 * 3 and len(set(pixels)) >= 4, "empty frame")
    # Check the bright ink of the value and both UTF-8 glyphs inside the controls.
    for left, top in ((156, 50), (11, 94), (23, 94)):
        require(any(pixels[3 * (y * 280 + x)] > 150 for y in range(top, top + 16)
                    for x in range(left, left + 10)), ("missing glyph", left, top))
    return pixels


def exercise(compiler, root, header):
    p = Project(compiler, root, "canvas", "panel.h", "provider.c", source("api.meo"))
    choices = prepare(p, header)
    report = p.inspect(choices)
    p.review(choices)
    package, rows = p.generate()
    require(set(rows) == set(choices) and all(r["outcome"] == "direct binding" for r in rows.values()),
            "missing or ungenerated operation")
    require(tree(package)["nuklear.h"] == hashlib.sha256(header.read_bytes()).hexdigest(), "header drift")
    app, pixels = consumer(p, package, source("main.meo"), frame)
    print("PASS", report["target"], "counter, UTF-8, collapse, pixels", flush=True)
    return p, report, package, app, pixels


def regressions(p, app, pixels):
    run(p.compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + p.compiler.suffix)
    require(frame(run(debug, cwd=app)) == pixels, "debug pixels differ")
    old, artifacts = tree(p.out), published(app)
    author = p.pkg / "meo.toml"
    original = author.read_text()
    put(author, original.replace("NK_INCLUDE_FIXED_TYPES=1", "NK_INCLUDE_FIXED_TYPES=0"))
    p.generate(error="Inconsistent panel features")
    put(author, original)
    provider = app.parent / "canvas/meo.toml"
    original = provider.read_text()
    put(provider, original.replace("NK_INCLUDE_VERTEX_BUFFER_OUTPUT=1", "NK_INCLUDE_VERTEX_BUFFER_OUTPUT=0"))
    failure = subprocess.run([p.compiler, "build"], cwd=app, capture_output=True, text=True, timeout=120)
    put(provider, original)
    require(failure.returncode == 1 and "provider.c:" in failure.stderr and
            "Inconsistent panel features" in failure.stderr and "previous executable preserved" in failure.stderr,
            failure.stderr[:1200])
    require(tree(p.out) == old and published(app) == artifacts, "failed build changed published output")
    exe = app / "build" / ("consumer" + p.compiler.suffix)
    require(frame(run(exe, cwd=app)) == pixels, "previous executable changed")
    print("PASS debug pixels, rejected flag drift and rollback", flush=True)
    return exe


def checked(p, image, pixels, sanitize):
    root, compiler = p.root, p.compiler
    env = dict(os.environ)
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
             "-DMEO_ALLOCATION_PROBE_ENTRY=panel_main", *("-D" + k + "=1" for k in FEATURES)]
    if sanitize:
        require(os.name != "nt", "sanitizers need POSIX Clang")
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
    src = image / "src/canvas"
    declarations = (src / "bindings.meo").read_text().split("\n", 1)[1]
    api = (src / "api.meo").read_text().split("\n", 1)[1].replace("public ", "")
    demo = source("main.meo").split("import canvas as ui;", 1)[1].replace("ui.", "")
    demo = demo.replace('argumentAt(0) == "desktop"', "false")
    results = {}
    for name in ("consumer", "interrupt", "allocation"):
        body, test = api, demo
        extra = []
        if name == "interrupt":
            marker = "if (visibleValue == 0)"
            require(body.count(marker) == 1, "missing interruption point")
            body = body.replace(marker, "checkpoint();\n                    " + marker)
            test = source("interrupt.meo")
            extra = ["-DMEO_WORKERS=1", "-DISOLATE_PROBE"]
        if name == "allocation":
            test = """void main() {
    own Panel panelOwner = new Panel();
    print(panelOwner.frame(5, 5, false, 0, 0));
    print(panelOwner.text().byteLength());
}
"""
        put(root / "sample.meo", "import std.console { print, readLine };\n" + declarations + body + "\n" + test)
        run(compiler, "--emit-c", "--c-header", image / "bindings.h", root / "sample.meo",
            root / "program.c", cwd=root)
        exe = root / ("probe_" + name + compiler.suffix)
        units = [FIXTURE.parent / "allocation_probe.c", image / "bindings.c", FIXTURE / "probe.c"]
        if os.name == "nt":
            build_windows_executable(compiler, exe, units, root, [root, image], flags + extra)
        else:
            run("/usr/bin/clang", "-std=c99", *flags, *extra, "-I", root, "-I", image,
                *units, "-o", exe, "-pthread", "-lm", cwd=root)

        def execute(*args, failed=False):
            result = subprocess.run([exe, *args], cwd=root, env=env, capture_output=True,
                                    text=True, timeout=30)
            peak = re.search(r"peak (\d+) final 0$", result.stderr, re.M)
            ledger = re.search(r"panels=(\d+) closed=\1 draws=(\d+) discarded=(\d+) live=0$", result.stderr, re.M)
            require(peak and ledger and "Sanitizer" not in result.stderr and
                    "MEO still waiting" not in result.stderr and result.returncode == int(failed),
                    (args, result.returncode, result.stdout[-60:], result.stderr[:1300]))
            if failed:
                require("MEO " in result.stderr and "failed" in result.stderr, (args, result.stderr))
            return result, dict(peak=int(peak[1]), final=0, closed=int(ledger[1]),
                                draws=int(ledger[2]), discarded=int(ledger[3]), native_live=0)

        result, metrics = execute("count")
        require(metrics["closed"] == 1, metrics)
        if name == "consumer":
            require(frame(result.stdout) == pixels and metrics["discarded"] == 1, metrics)
        elif name == "interrupt":
            require(result.stdout.strip() == "42" and metrics["discarded"] == 2 and
                    metrics["draws"] == 2, (result.stdout, metrics))
        else:
            require(result.stdout.splitlines() == ["0", "0"], result.stdout)
            sites = int(re.search(r"allocation attempts ([1-9]\d*)", result.stderr)[1])
            for site in range(1, sites + 1):
                for mode in ("once", "repeat"):
                    execute(str(site), mode, failed=True)
            metrics["sites_per_mode"] = sites
        results[name] = metrics
        print("PASS", name, metrics, flush=True)
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--header", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--if-available", action="store_true", help="skip only a missing vendor header")
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if args.if_available and not args.header.exists():
        print("SKIP optional pinned Nuklear header")
        sys.exit(0)
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="panel bindings ") as folder:
        root = Path(folder).resolve()
        p, report, image, app, pixels = exercise(args.compiler.resolve(strict=True), root, args.header)
        exe = regressions(p, app, pixels)
        backend = desktop(exe, app, root, pixels, 280, 150, frame) if args.desktop else None
        results = checked(p, image, pixels, args.sanitize)
        if args.report:
            generated = [image / "bindings.c", image / "bindings.h", image / "src/canvas/bindings.meo",
                         image / "operations.h", image / "panel.h"]
            evidence = dict(target=report["target"], tools=report["tools"], files=tree(image),
                            generated_bytes={f.name: f.stat().st_size for f in generated},
                            probes=results, desktop=backend, rgb_sha256=hashlib.sha256(pixels).hexdigest(),
                            native_allocation_faults=5, partial_stops=9, sanitized=args.sanitize,
                            leak_detection=args.sanitize and sys.platform == "linux")
            put(args.report, json.dumps(evidence, sort_keys=True, indent=2) + "\n")
