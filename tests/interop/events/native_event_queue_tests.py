"""Phase 16.1. Compare configured channels with the unmodified runtime ABI."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
from copy import deepcopy
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

from tests.interop.bindings.native_author_tests import require
from tests.interop.events.native_events_tests import FIXTURE, checked, decisions
from tests.interop.bindings.native_generation_tests import ROOT, Project, tree, put, run
from native_bindings import render
from native_events import review
from tests.support.test_support import build_windows_executable

HERE = FIXTURE.parent / "events161"


def options_v2():
    return dict(version=2, capacity=8, byte_budget=1024,
                fields=["code", dict(name="value", type="unsigned int"),
                        dict(name="text", type="utf8", length="length", max_bytes=8)],
                coalesce=dict(field="code", equals=2, replaceable=True))


def package(compiler, root, fixture, options):
    p = Project(compiler, root, "receiver", "vendor.h", "provider.c", (fixture / "api.meo").read_text())
    for name in ("vendor.h", "provider.c"):
        shutil.copyfile(fixture / name, p.pkg / name)
    put(p.pkg / "VERSION", "2.0\n")
    functions = decisions()
    functions["listen_events"]["events"].update(options)
    report = p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    require(rows["listen_events"]["events"] == functions["listen_events"]["events"], rows)
    return p, report, image


def invalid(p, image, report):
    before = tree(p.out)
    functions = decisions()
    options = functions["listen_events"]["events"]
    options.update(options_v2())
    bad = [(dict(version=3), "event version"), (dict(capacity=True), "capacity"),
           (dict(capacity=0), "capacity"), (dict(capacity=1025), "capacity"),
           (dict(capacity=2**63), "capacity"), (dict(byte_budget=1023), "requires 1024"),
           (dict(byte_budget=1048577), "byte_budget"), (dict(overflow="overwrite"), "reject-new"),
           (dict(coalesce=dict(field="slot", equals=1, replaceable=True)), "replaceable"),
           (dict(coalesce=dict(field="code", equals=1, replaceable=False)), "replaceable"),
           (dict(fields=[dict(name="value", type="short")]), "scalar layout"),
           (dict(fields=["text"]), "plain C int"),
           (dict(fields=[dict(name="text", type="utf8", length="value", max_bytes=8)]), "length"),
           (dict(fields=[dict(name="text", type="utf8", length="length", max_bytes=0)]), "max_bytes"),
           (dict(fields=[dict(name="text", type="bytes", length="length", max_bytes=8)]), "const unsigned")]
    for fields, error in bad:
        try:
            review(report["discovery"], functions, "listen_events", dict(options, **fields))
        except ValueError as exc:
            require(error in str(exc), (fields, str(exc)))
        else:
            raise AssertionError(fields)
    options["byte_budget"] -= 1
    p.review(functions, error="functions.listen_events.events: event channel requires 1024")
    require(before == tree(p.out) and image.is_dir(), "rejection damaged previous output")
    return len(bad)


def compile_probe(p, name, src, image, sanitize, *flags):
    root = p.root
    compiler = p.compiler
    exe = root / (name + compiler.suffix)
    includes = [root, image, FIXTURE.parent, TESTS / "memory/allocations/providers"]
    env = dict(os.environ)
    if os.name == "nt":
        build_windows_executable(compiler, exe, [src], root, includes, list(flags))
    else:
        if sanitize:
            flags = [*flags, "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                     "-fno-omit-frame-pointer"]
            env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
        run("/usr/bin/clang", "-std=c99", *flags, *(x for path in includes for x in ("-I", path)),
            src, "-o", exe, "-pthread", "-lm", cwd=root)
    return exe, env


def boundaries(p, sanitize):
    approved = json.loads(p.approved.read_bytes())
    results = {}
    for capacity, raw in [(1, False), (4, True), (8, False), (1024, False)]:
        contracts = deepcopy(approved["contracts"])
        spec = contracts["listen_events"]["events"]
        spec.update(capacity=capacity, byte_budget=1048576)
        if raw:
            spec["fields"][-1].update(type="bytes", name="raw")
        files, _ = render("receiver", "vendor.h", approved["report"], contracts)
        image = p.root / f"edge{capacity}"
        image.mkdir()
        for name in ("bindings.h", "bindings.c"):
            (image / name).write_bytes(files[name])
        for name in ("vendor.h", "provider.c"):
            shutil.copyfile(p.pkg / name, image / name)
        exe, env = compile_probe(p, "edge", HERE / "bounds.c", image, sanitize,
                                 f"-DLIMIT={capacity}", f"-DRAW_BYTES={int(raw)}")
        size, charge, wakes = map(int, run(exe, cwd=p.root, env=env).split())
        require(size == capacity and charge == 128 + 112 * size and wakes == size + 3 + 5 * raw,
                (size, charge, wakes))
        results[str(size)] = dict(channel_bytes=charge, wakes=wakes, raw=raw)
    return results


def account(p, image, sanitize):
    api = (HERE / "api.meo").read_text().split("\n", 1)[1].replace("public int64 verify", "int64 verify")
    bindings = (image / "src/receiver/bindings.meo").read_text().split("\n", 1)[1]
    put(p.root / "probe.meo", "import std.console { print };\n" + bindings + api +
        "\nvoid main() { print(verify()); }\n")
    run(p.compiler, "--emit-c", "--c-header", image / "bindings.h", p.root / "probe.meo",
        p.root / "program.c", cwd=p.root)
    exe, env = compile_probe(p, "account", HERE / "account.c", image, sanitize,
                             "-DMEO_RUNTIME_VALIDATE", "-DMEO_WORKERS=1", "-DISOLATE_PROBE",
                             "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS")

    def execute(*args, failed=False):
        r = subprocess.run([exe, *args], cwd=p.root, env=env, capture_output=True, text=True, timeout=25)
        require(r.returncode == int(failed) and "final 0" in r.stderr and "pending 0" in r.stderr
                and "Sanitizer" not in r.stderr and "MEO still waiting" not in r.stderr, r)
        if failed:
            require("failed" in r.stderr, r)
        else:
            require(r.stdout.strip() == "42", r)
        return r.stderr

    data = execute("count")
    sites = int(re.search(r"allocation attempts ([1-9]\d*)", data)[1])
    for site in range(1, sites + 1):
        for mode in ("once", "repeat"):
            execute(str(site), mode, failed=True)
    counts = {key: int(n) for key, n in re.findall(r"(\w+) (\d+)", data)}
    counts.update(sites_per_mode=sites)
    return counts


def widgets(compiler, root, archive):
    host = {"win32": "windows", "linux": "linux", "darwin": "macos"}[sys.platform]
    baseline = json.loads((ROOT / "tests/baselines/native/publication.json").read_bytes())["hosts"][host]["widgets"]
    require(hashlib.sha256(archive.read_bytes()).hexdigest() == baseline["archive_sha256"],
            "expected the verified 15.11 widgets.zip for this host")
    with zipfile.ZipFile(archive) as z:
        api = z.read("widgets/src/widgets/api.meo").decode() + (HERE / "burst.meo").read_text()
        p = Project(compiler, root, "widgets", "tree.h", "provider.c", api)
        for name in ("tree.h", "tree.a", "meo.toml", "VERSION"):
            (p.pkg / name).write_bytes(z.read("widgets/" + name))
        functions = json.loads(z.read("decisions.json"))["functions"]
    return queued_consumer(compiler, p, functions, baseline["rgb_sha256"])


def queued_consumer(compiler, p, functions, expected):
    from tests.interop.projects.native_desktop import consumer
    from tests.interop.providers.native_lvgl_tests import frame, source
    functions["treeStart"]["events"].update(version=2, capacity=8, byte_budget=512)
    p.inspect(functions)
    p.review(functions)
    image, _ = p.generate()
    main = source("main.meo")
    require(main.count("print(ui.counter") == 1, "missing LVGL entry point")
    main = main.replace("print(ui.counter", "ui.burst();\n    print(ui.counter")
    app, pixels = consumer(p, image, main, frame)
    run(compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + compiler.suffix)
    digest = hashlib.sha256(pixels).hexdigest()
    require(frame(run(debug, cwd=app)) == pixels and digest == expected, "LVGL frame drift")
    print("PASS LVGL eight queued clicks, ninth rejected, balanced close and original RGB frame")
    return dict(rgb_sha256=digest, delivered=8, rejected=1, live=0)


def verify(args, root):
    compiler = args.compiler.resolve(strict=True)
    p, report, image = package(compiler, root / "typed", HERE, options_v2())
    app, lines = p.consumer(image)
    require(lines == ["42"], lines)
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("consumer" + compiler.suffix), cwd=app) == "42", "debug")
    print("PASS eight events, copied UTF-8, coalescing, stale keys and cancellation", flush=True)
    result = dict(target=report["target"], sanitized=args.sanitize, files=tree(image))
    result["invalid"] = invalid(p, image, report)
    result["edges"] = boundaries(p, args.sanitize)
    print("PASS rejected decisions and boundary queues", result["edges"], flush=True)
    result["ledger"] = account(p, image, args.sanitize)
    print("PASS accounting", result["ledger"], flush=True)
    p, _, image = package(compiler, root / "race", FIXTURE, dict(version=2, byte_budget=512))
    result["probes"] = checked(p, image, args.sanitize, queued=True)
    if args.widgets:
        result["widgets"] = widgets(compiler, root / "gui", args.widgets)
    else:
        print("SKIP optional LVGL burst, supply a 15.11 widgets.zip for this host")
    if args.report:
        put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--widgets", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if args.sanitize and os.name == "nt":
        parser.error("sanitizers require POSIX Clang")
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo queue ") as work:
        verify(args, Path(work).resolve())
