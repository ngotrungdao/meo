"""Reviewed native event generation, real consumer and deterministic teardown."""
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
import subprocess
import sys
import tempfile

from tests.interop.bindings.native_author_tests import VALUE, binding, require
from tests.interop.bindings.native_generation_tests import ROOT, Project, tree, put, run, published


from tests.support.test_support import build_windows_executable


FIXTURE = ROOT / "tests/interop/events/events157"


def decisions():
    options = dict(name="Feed", handler="receive", stop="detach_events", validate="current_object",
                   identity=["slot", "generation"], fields=["code", "value"], thread="main",
                   posts="any", delivery="queued", capacity=4, overflow="reject-new", coalesce="none",
                   failure="null-quiescent", release="stop-then-ack")
    return dict(listen_events=dict(events=options), detach_events=dict(event_for="listen_events"),
                current_object=dict(event_for="listen_events"), command=binding(VALUE, VALUE),
                balance=binding(VALUE))


def exercise(compiler, work):
    p = Project(compiler, work, "receiver", "vendor.h", "provider.c", (FIXTURE / "api.meo").read_text())
    for name in ("vendor.h", "provider.c"):
        shutil.copyfile(FIXTURE / name, p.pkg / name)
    put(p.pkg / "VERSION", "1.0\n")
    functions = decisions()
    report = p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    selection = rows["listen_events"]
    require(len(selection["exports"]) == 7 and selection["events"] == functions["listen_events"]["events"]
            and all(rows[n]["unit_line"] == selection["unit_line"] for n in ("detach_events", "current_object")),
            rows)
    adapter = (image / "bindings.c").read_text()
    require("notice->temporary" not in adapter and "notice->value" in adapter, "copied unapproved field")
    app, lines = p.consumer(image)
    require(lines == ["42"], lines)
    run(compiler, "build", "--debug", cwd=app)
    exe = app / "build/debug" / ("consumer" + compiler.suffix)
    require(run(exe, cwd=app) == "42", "debug output changed")
    print("PASS", report["target"], "generated event delivery, release and debug", flush=True)
    return p, report, image, app


def rejections(p, app):
    original, outputs, author = tree(p.out), published(app), tree(p.pkg)
    decisions_now = decisions()
    invalid = [
        ("fields", ["temporary"], "plain C int field"),
        ("fields", ["code", "code"], "distinct event fields"),
        ("identity", ["slot"], "including generation"),
        ("identity", ["slot", "generation", "another"], "validation of subscription"),
        ("capacity", 5, "four FIFO slots"),
        ("coalesce", "latest", "four FIFO slots"),
        ("overflow", "overwrite", "reject-new"),
        ("delivery", "immediate", "queued notifications"),
        ("thread", "worker", "entry-thread"),
        ("failure", "retained", "quiescent failure"),
        ("release", "drop", "stop-then-ack"),
    ]
    for key, value, error in invalid:
        bad = deepcopy(decisions_now)
        bad["listen_events"]["events"][key] = value
        p.review(bad, error=error)
    p.review(dict(decisions_now, current_object=dict(exclude="omitted validation")), error="event_for")
    p.review(dict(decisions_now, detach_events=dict(event_for="command")), error="invalid event_for")
    bad = deepcopy(decisions_now)
    bad["listen_events"]["events"]["handler"] = "missingHandler"
    p.review(bad)
    p.generate(error="functions.listen_events")
    p.review(decisions_now)
    header = p.pkg / "vendor.h"
    # Preserve the original bytes even when the fixture was archived on
    # another host. Text I/O normalizes CRLF and changes the author hash.
    code = header.read_bytes()
    header.write_bytes(code.replace(b"typedef void (*Notify)", b"typedef int (*Notify)"))
    p.generate(error="changed")
    p.inspect(decisions_now)
    p.review(decisions_now, error="fixed void callback")
    header.write_bytes(code)
    require(tree(p.out) == original and tree(p.pkg) == author and published(app) == outputs,
            "failed review or regeneration changed published or author files")
    require(run(p.compiler, "run", cwd=app) == "42", "prior consumer no longer works")
    print("PASS rejected event contracts, changed signature, source mapping and rollback", flush=True)


def checked(p, image, sanitize, queued=False):
    root, compiler = p.root, p.compiler
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_WORKERS=1", "-DISOLATE_PROBE", "-DMEO_REPORT_LIVE_BYTES"]
    env = dict(os.environ)
    if sanitize:
        require(os.name != "nt", "sanitizers require POSIX Clang")
        flags.extend(["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"])
        env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
    if queued:
        flags.append("-DEVENT_QUEUE_V2")
    declarations = (image / "src/receiver/bindings.meo").read_text().split("\n", 1)[1]
    includes = [root, image, FIXTURE.parent]
    results = {}
    for name in ("production", "barriers"):
        if name == "production":
            code = (FIXTURE / "api.meo").read_text().split("\n", 1)[1].replace("public int64 verify", "int64 verify")
            code = "import std.console { print };\n" + declarations + code + "\nvoid main() { print(verify()); }\n"
            sources = [ROOT / "tests/memory/allocations/providers/allocation_probe.c", image / "bindings.c", image / "provider.c"]
            expected = "42"
        else:
            code = declarations + (FIXTURE / "barriers.meo").read_text()
            if queued:
                # Contention happens after dispatch parks in this version.
                code = code.replace("FeedOverflow() != 2", "FeedOverflow() != 0")
            sources = [FIXTURE / "probe.c"]
            expected = "attempts=3 starts=2 stops=1 acks=1 released=2 workers=0 pending=0"
        put(root / "probe.meo", code)
        run(compiler, "--emit-c", "--c-header", image / "bindings.h", root / "probe.meo",
            root / "program.c", cwd=root)
        exe = root / (name + compiler.suffix)
        if os.name == "nt":
            build_windows_executable(compiler, exe, sources, root, includes, flags)
        else:
            run("/usr/bin/clang", "-std=c99", *flags, *(x for path in includes for x in ("-I", path)),
                *sources, "-o", exe, "-pthread", "-lm", cwd=root)
        result = subprocess.run([exe], cwd=root, env=env, timeout=30, text=True, capture_output=True)
        match = re.search(r"^peak ([1-9]\d*) final 0$", result.stderr, re.M)
        require(result.returncode == 0 and result.stdout.strip() == expected and match
                and "MEO still waiting" not in result.stderr and "Sanitizer" not in result.stderr, result)
        results[name] = dict(output=result.stdout.strip(), peak=int(match[1]), final=0)
        if name == "barriers":
            sizes = re.search(r"channel (\d+) runtime (\d+) charge (\d+)", result.stderr)
            require(sizes and int(sizes[3]) == 64, result.stderr)
            results[name].update(channel_bytes=int(sizes[1]), runtime_bytes=int(sizes[2]), charge=int(sizes[3]))
        print("PASS", name, results[name], flush=True)
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="event bindings ") as folder:
        p, report, image, app = exercise(args.compiler.resolve(strict=True), Path(folder).resolve())
        results = checked(p, image, args.sanitize)
        rejections(p, app)
        if args.report:
            evidence = dict(target=report["target"], tools=report["tools"], files=tree(image), probes=results,
                            events=decisions()["listen_events"]["events"], sanitized=args.sanitize,
                            leak_detection=args.sanitize and sys.platform == "linux")
            put(args.report, json.dumps(evidence, sort_keys=True, indent=2) + "\n")
