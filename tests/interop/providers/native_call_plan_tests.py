"""Phase 16.3. Compare reviewed call plans with independent C and Meo consumers."""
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

from tests.interop.bindings.native_author_tests import HANDLE, TEXT, VALUE, VOID, binding, require
from native_bindings import reviewed_calls
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.bindings.native_generation_tests import Project, ROOT, put, run, tree, published

HERE = ROOT / "tests/interop/bindings/calls163"
SIGNATURES = {
    "createItem": "struct Item *(void)",
    "setWidth": "int (struct Item *, short)",
    "copyText": "int (struct Item *, const char *, int)",
    "adopt": "int (struct Board *, struct Item *)",
    "seal": "int (struct Item *)",
    "releaseItem": "void (struct Item *)",
    "detach": "void (struct Board *, struct Item *)",
    "state": "int (int, int *)",
}
BOARD = ("board", "struct Board *", "receiver")
PARAMS = [BOARD, ("width", "int64_t", "value"), ("label", "const char *", "copy")]
STEPS = [
    ("set", "setWidth", ["child", ("narrow", "width")]),
    ("set", "copyText", ["child", "label", ("length", "label", "bytes", 8)]),
    ("adopt", "adopt", ["board", "child"]),
    ("set", "seal", ["child"]),
]


def calls(params=PARAMS, steps=STEPS, release="releaseItem", rollback="detach", ownership="independent",
          nullable=(1,), field="generation"):
    plan = reviewed_calls(SIGNATURES, SIGNATURES)
    plan.construct("stagedItem", params, ("createItem", []), steps, ownership=ownership,
                   release=release, rollback=rollback)
    plan.wrapper("boardState", "state", [BOARD], [("field", field), ("omit",)], nullable=nullable,
                 public=True)
    return plan.render()


def decisions():
    return dict(boardOpen=binding(dict(kind="owned", nullable=True, transfer="nonnull", release="boardClose"),
                                  errors="null"),
                boardClose=binding(VOID, dict(kind="release", nullable=False)),
                boardBuild=binding(VALUE, HANDLE, VALUE, TEXT, errors="zero"),
                boardRead=binding(VALUE, HANDLE, VALUE, errors="negative"),
                boardRemove=binding(VALUE, HANDLE, VALUE, errors="zero"),
                boardState=binding(VALUE, HANDLE), boardTrace=binding(VALUE),
                boardLive=binding(VALUE), boardFail=binding(VOID, VALUE))


def invalid():
    def operand(value):
        return dict(steps=[("set", "setWidth", ["child", value])])
    bad = [
        (dict(rollback=None), "missing parent rollback"),
        (dict(release=None), "single direct release"),
        (dict(rollback="seal"), "non-failing"),
        (dict(ownership="maybe"), "ambiguous"),
        (dict(steps=STEPS + [STEPS[2]]), "adoption requires"),
        (dict(steps=STEPS[2:], rollback=None), "missing parent rollback"),
        (dict(steps=[("adopt", "seal", ["child"])]), "adoption requires"),
        (dict(steps=[("set", "adopt", ["board", "absent"])]), "child operation"),
        (dict(steps=[("set", "unknown", ["child"])]), "dependency"),
        (dict(field="generation++"), "identifier"),
        (dict(params=[*PARAMS, BOARD]), "duplicate"),
        (dict(params=[*PARAMS[:2], ("label", "const char *", "retain")]), "lifetime"),
        (dict(nullable=()), "nullable"),
        (operand("width + 1"), "identifier"), (operand(2**31), "constant"),
        (operand(("expr", "run()")), "unsupported projection"),
        (operand(("narrow", "absent")), "missing parameter"),
        (operand(("length", "label", "elements", 8)), "bytes"),
        (operand(("length", "label", "bytes", 0)), "bytes"),
        (operand(("field", "generation", -1)), "index"),
    ]
    for kw, reason in bad:
        try:
            calls(**kw)
        except ValueError as e:
            require(reason in str(e), (kw, str(e)))
        else:
            raise AssertionError(kw)
    # A child adopted by its factory needs a provider rollback even
    # when there is no distinct transfer step. Never release it directly.
    api = dict(SIGNATURES, createItem="struct Item *(struct Board *)")
    plan = reviewed_calls(api, api)
    try:
        plan.construct("attached", [BOARD], ("createItem", ["board"]), [STEPS[-1]], ownership="parent")
    except ValueError as exc:
        require("missing parent rollback" in str(exc), exc)
    else:
        raise AssertionError("unsafe parent-owned factory")
    require(not plan.names, "failed plan leaked a callable")
    return len(bad) + 1


def account(p, image, sanitize, fixture=HERE, header=None):
    bindings = (image / "src/sample/bindings.meo").read_text().split("\n", 1)[1]
    api = (fixture / "api.meo").read_text().split("\n", 1)[1].replace("public int64 verify", "int64 verify")
    put(p.root / "probe.meo", "import std.console { print };\n" + bindings + api +
        "\nvoid main() { print(verify()); }\n")
    run(p.compiler, "--emit-c", "--c-header", header or image / "bindings.h", p.root / "probe.meo",
        p.root / "program.c", cwd=p.root)
    counts = sweep_program(p, image, sanitize, fixture, "42")
    require(counts["owners"], counts)
    return counts


def sweep_program(p, image, sanitize, fixture, expected, *flags):
    """Run the program in program.c with every allocation denied once and persistently."""
    exe, env = compile_probe(p, "account", fixture / "account.c", image, sanitize,
                             "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
                             "-DISOLATE_PROBE", "-DMEO_WORKERS=1", *flags)

    def execute(*args, failed=False):
        r = subprocess.run([exe, *args], env=env, cwd=p.root, text=True, capture_output=True, timeout=25)
        require(r.returncode == int(failed) and "final 0" in r.stderr and "Sanitizer" not in r.stderr
                and re.search(r"owners (\d+) releases \1 pending 0", r.stderr), r)
        if failed:
            require("failed" in r.stderr or "OutOfMemoryException" in r.stderr, r)
        else:
            require(r.stdout.strip() == expected and "unobserved" not in r.stderr, r)
        return {k: int(v) for k, v in re.findall(r"(\w+) (\d+)", r.stderr)}

    data = execute("count")
    require(data["attempts"] and data["owners"] == data["releases"], data)
    for i in range(1, data["attempts"] + 1):
        for mode in ("once", "repeat"):
            execute(str(i), mode, failed=True)
    return data


def verify(args, root):
    compiler = args.compiler.resolve(strict=True)
    p = Project(compiler, root, "sample", "board.h", "provider.c", (HERE / "api.meo").read_text())
    for file in ("board.h", "provider.c"):
        shutil.copyfile(HERE / file, p.pkg / file)
    put(p.pkg / "VERSION", "1.0\n")
    put(p.pkg / "calls.h", calls())
    functions = decisions()
    report = p.inspect(functions)
    p.review(functions)
    image, _ = p.generate()
    result = dict(target=report["target"], tools=report["tools"], files=tree(image),
                  sanitized=args.sanitize, leak_detection=args.sanitize and sys.platform == "linux",
                  generated_bytes=(image / "calls.h").stat().st_size, invalid=invalid())
    exe, env = compile_probe(p, "reference", HERE / "reference.c", image, args.sanitize)
    data = list(map(int, run(exe, cwd=root, env=env).split()))
    require(data[:-2] == [123456789, 19, 1289, 123789, 1234789, 123456789] and data[-1] == data[-2], data)
    result.update(traces=data[:-2], reference_allocations=data[-2], reference_frees=data[-1],
                  native_sites_per_mode=3)
    print("PASS reference, five rejected stages, aliasing, bounds and native failures", data, flush=True)
    app, lines = p.consumer(image)
    require(lines == ["42"], lines)
    run(compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + compiler.suffix)
    require(run(debug, cwd=app) == "42", "debug mismatch")
    print("PASS release, debug, throwing arguments, stale keys, repeated close and task cancellation", flush=True)
    old, artifacts = tree(p.out), published(app)
    put(p.pkg / "calls.h", calls(field="removed"))
    p.generate(error="calls.h")
    require(tree(p.out) == old and published(app) == artifacts, "lost previous image")
    # A type-incompatible member is rejected by the target C compiler,
    # even if it could be implicitly converted on a particular target.
    consumer = app.parent / "sample" / "calls.h"
    invalid_header = calls(field="item")
    put(consumer, invalid_header)
    bad_line = next(i for i, line in enumerate(invalid_header.splitlines(), 1)
                    if "field type mismatch" in line)
    failure = subprocess.run([compiler, "build"], cwd=app, text=True, capture_output=True, timeout=90)
    require(failure.returncode and f"calls.h:{bad_line}:" in failure.stderr and
            "field type mismatch" in failure.stderr and "previous executable preserved" in failure.stderr
            and published(app) == artifacts, failure)
    result["failure_line"] = bad_line
    put(consumer, calls())
    require(run(compiler, "run", cwd=app) == "42", "previous consumer broken")
    result["ledger"] = account(p, image, args.sanitize)
    print("PASS previous publication and runtime failures", result["ledger"], flush=True)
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
    with tempfile.TemporaryDirectory(prefix="meo call plan ") as folder:
        verify(args, Path(folder).resolve())
