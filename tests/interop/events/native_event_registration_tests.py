"""Phase 16.2. Exercise independent subscriptions through one generated binding."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

from tests.interop.bindings.native_author_tests import require
from tests.interop.events.native_events_tests import decisions
from tests.interop.events.native_event_queue_tests import compile_probe, options_v2, package
from tests.interop.bindings.native_generation_tests import ROOT, put, run, tree
from native_events import review

HERE = ROOT / "tests/interop/events/events162"
FLAGS = ("-DMEO_RUNTIME_VALIDATE", "-DMEO_WORKERS=1", "-DISOLATE_PROBE",
         "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS")


def options():
    return dict(options_v2(), version=3, registrations=2, capacity=4, byte_budget=1232)


def rejected(p, report):
    prior = tree(p.out)
    functions = decisions()
    spec = functions["listen_events"]["events"]
    spec.update(options())
    bad = [(dict(registrations=n), "registrations") for n in (1, 0, -1, 1025, True, 2**63)]
    bad += [(dict(version=2), "version 3"), (dict(version=4), "event version"),
            (dict(byte_budget=1231), "requires 1232"),
            (dict(registrations=1024, capacity=1024, byte_budget=1048576), "exceeds")]
    for change, error in bad:
        try:
            review(report["discovery"], functions, "listen_events", dict(spec, **change))
        except ValueError as exc:
            require(error in str(exc), (change, exc))
        else:
            raise AssertionError(change)
    review(report["discovery"], functions, "listen_events",
           dict(spec, registrations=1024, byte_budget=1048576))
    spec["byte_budget"] -= 1
    p.review(functions, error="functions.listen_events.events: event registry requires 1232")
    require(tree(p.out) == prior, "failed review changed published output")
    return len(bad)


def exports(p, app):
    lib = app.parent / "receiver"
    api = lib / "src/receiver/api.meo"
    original = api.read_text()
    bindings = api.with_name("bindings.meo")
    generated = bindings.read_text()
    put(bindings, "module receiver;\n")
    put(api, 'module receiver;\nexport "C" int64 good() { return 42; }\n')
    run(p.compiler, "build", cwd=lib)
    put(bindings, generated)
    prior = tree(lib / "build")
    require(prior, "missing control library")
    for code, span in [
            ('module receiver;\nexport "C" int64 bad(own NativeCallback ownerData) { return 42; }\n',
             "api.meo:2: NativeCallback is currently supported only as a strong local"),
            (original + '\nexport "C" int64 bad() { return verify(); }\n',
             "bindings.meo:27: tasks require an executable scheduler")]:
        put(api, code)
        result = subprocess.run([p.compiler, "build"], cwd=lib, capture_output=True, text=True, timeout=45)
        require(result.returncode and span in result.stderr.splitlines()[0]
                and "previous bundles preserved" in result.stderr, result)
        require(prior == tree(lib / "build"), "failed export damaged published library")
    put(api, original)


def emit(p, image, code):
    declarations = (image / "src/receiver/bindings.meo").read_text().split("\n", 1)[1]
    put(p.root / "probe.meo", "import std.console { print };\n" + declarations + code)
    run(p.compiler, "--emit-c", "--c-header", image / "bindings.h", p.root / "probe.meo",
        p.root / "program.c", cwd=p.root)


def execute(build, *args, failed=False):
    exe, env = build
    r = subprocess.run([exe, *args], cwd=exe.parent, env=env, capture_output=True, text=True, timeout=25)
    require(r.returncode == int(failed) and "final 0" in r.stderr and "pending 0" in r.stderr
            and "Sanitizer" not in r.stderr and "MEO still waiting" not in r.stderr, r)
    require(("failed" in r.stderr or "OutOfMemoryException" in r.stderr) if failed else r.stdout.strip() == "42", r)
    # With persistent OOM the await itself cannot acquire a weak handle.
    # The child failure must still be the first diagnostic.
    if "unobserved task" in r.stderr:
        # POSIX ASan may print a context-switch warning before the program.
        first = re.sub(r"\A==\d+==WARNING: ASan doesn't fully support makecontext/swapcontext "
                       r"functions and may produce false positives in some cases!\n", "", r.stderr)
        require(failed and args[-1] == "repeat" and
                first.startswith("MEO unobserved task exception 'OutOfMemoryException'") and
                "weak handle acquisition failed" in first, r)
    return {key: int(n) for key, n in re.findall(r"(\w+) (\d+)", r.stderr)}


def accounting(p, image, sanitize):
    code = (HERE / "api.meo").read_text().split("\n", 1)[1].replace("public int64 verify", "int64 verify")
    emit(p, image, code + (HERE / "budgets.meo").read_text())
    probe = compile_probe(p, "account", HERE / "account.c", image, sanitize, *FLAGS)
    ledger = execute(probe, "count")
    print("PASS per-owner ledger", ledger, flush=True)
    require(ledger["attempts"] > 0, ledger)
    for mode in ("once", "repeat"):
        for site in range(1, ledger["attempts"] + 1):
            execute(probe, str(site), mode, failed=True)
        for channel in ("native1", "native2"):
            execute(probe, channel, mode)
    for resource, limit in (("REQUESTS", 1), ("BYTES", 64)):
        limited = compile_probe(p, resource, HERE / "account.c", image, sanitize, *FLAGS,
                                "-DDENY_BUDGET", f"-DMEO_IO_ISOLATE_{resource}={limit}")
        execute(limited)
    print("PASS managed and native failures, isolated request and byte limits", flush=True)
    return ledger


def verify(args, root):
    p, report, image = package(args.compiler.resolve(strict=True), root, HERE, options())
    app, lines = p.consumer(image)
    require(lines == ["42"], lines)
    run(p.compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("consumer" + p.compiler.suffix), cwd=app) == "42", "debug")
    print("PASS interleaved owners, throw, rollback, cancellation and reverse acknowledgement", flush=True)
    result = dict(target=report["target"], sanitized=args.sanitize, files=tree(image), events=options(),
                  leak_detection=args.sanitize and sys.platform == "linux")
    result["invalid"] = rejected(p, report)
    exports(p, app)
    print("PASS rejected decisions and preserved library bundles", flush=True)
    exe, env = compile_probe(p, "identity", HERE / "identity.c", image, args.sanitize)
    result["identity_refunds"] = int(run(exe, cwd=p.root, env=env))
    require(result["identity_refunds"] == 4, result)
    print("PASS cross-turn denial, terminal ticket and registration generation", flush=True)
    result["ledger"] = accounting(p, image, args.sanitize)
    emit(p, image, (HERE / "barriers.meo").read_text())
    result["barriers"] = execute(compile_probe(p, "barriers", HERE / "barriers.c", image,
                                              args.sanitize, *FLAGS))
    print("PASS competing producer, foreign acknowledgement and shutdown", result["barriers"], flush=True)
    if args.report:
        put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if args.sanitize and os.name == "nt":
        parser.error("sanitizers require POSIX Clang")
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo owners ") as work:
        verify(args, Path(work).resolve())
