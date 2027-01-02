"""Synchronous typed replies in CLI projects, installed packages and fault probes."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from copy import deepcopy
import os
import sys
import subprocess
from types import SimpleNamespace
import json
import re
import shutil
import tempfile
import time

from tests.interop.bindings.native_author_tests import VALUE, binding, require
from native_bindings import render
from tests.interop.providers.native_call_plan_tests import sweep_program
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.bindings.native_generation_tests import Project, ROOT, published, put, run, tree
from tests.interop.providers.native_types_tests import invoke, lsp_rejection
from tests.tooling.lsp.lsp_feature_tests import LspClient, test_uri
from tests.support.test_support import build_windows_executable

HERE = ROOT / "tests/interop/replies/reply17"
COMPARE = """module compare;
extern "C" int64 decide(int64 aValue, c_reply<(int64, int64), bool> policyValue);
bool less(int64 aValue, int64 bValue) { return aValue < bValue; }
void main() { unsafe { decide(2, less); } }
"""


def baseline(compiler, root):
    run(compiler, "create", "cli", "compare", cwd=root)
    app = root / "compare"
    run(compiler, "build", cwd=app)
    before = published(app)
    path = app / "src/compare/main.meo"
    put(path, COMPARE)
    errors = []
    for cmd in ("check", "build"):
        r = invoke(compiler, app, cmd)
        require(r.returncode and "main.meo:2:" in r.stderr and "c_reply requires" in r.stderr, r)
        errors.append(r.stderr.split("main.meo:", 1)[1].splitlines()[0])
        require(published(app) == before, "rejection replaced previous output")
    require(errors[0] == errors[1], errors)
    lsp_rejection(compiler, app, path, "c_reply requires", 2)
    stats = dict(comparator=errors[0], preserved=True, **legacy_output(compiler, root))
    print("PASS baseline", stats, flush=True)
    return stats


def legacy_output(compiler, root):
    """Measure the two unchanged projects on both revisions."""
    stats = {}
    for fixture, header in (("scalar166a", "scalar.h"), ("sync166", "provider.h")):
        folder = HERE.parent / fixture
        put(root / "sample.meo", (folder / ("main.meo" if fixture == "scalar166a" else "direct.meo")).read_text().split("\n", 1)[1])
        out = root / "program.c"
        start = time.monotonic()
        run(compiler, "--emit-c", "--c-header", folder / header, root / "sample.meo", out, cwd=root)
        stats[fixture] = dict(emit_ms=round((time.monotonic() - start)*1000, 2),
                              bytes=out.stat().st_size,
                              bridges=re.findall(r"^MEO_DEFINE_REPLY\(.*", out.read_text(), re.M))
        require(stats[fixture]["bridges"], fixture)
    return stats


def decisions():
    text = dict(encoding="UTF-8", unit="bytes", limit=1048576, input="copy",
                output="caller-buffer", capacity="argument", retain=False, release="after-dispatch")
    snapshots = dict(direction="input", count="per-array", order="insertion",
                     limit=1024, duplicate="reject", ownership="copy", release="after-dispatch")
    handles = dict(owner="caller", lifetime="call", access="weak-read", expired="null",
                   unknown="stop", retain=False, forward=False)

    def reply(provider, inputs, output, **extra):
        return dict(reply=dict(provider=provider, result="int64", inputs=inputs, output=output,
                               lifetime="call", thread="caller", reentrant=False, stop=1,
                               cleanup="before-return", **extra))

    return dict(decide=reply(["int64"], ["int64", "int64"], "bool"),
                mixed=reply(["int64"]*4, ["int64", "bool", "float64", "char4"], "int64"),
                point=reply([], ["struct Point"], "struct Point"),
                moveBox=reply([], ["struct Box", "int64"], "struct Box"),
                label=reply(["int64"], ["copy string", "copy string"], "copy string", text=text),
                acceptLabel=reply([], ["copy string"], "bool", text=text),
                sample=reply(["int64"], ["copy List<int64>", "copy Map<int64, int64>",
                                         "copy Set<int64>"], "int64", snapshots=snapshots),
                consult=reply(["weak Item", "weak Other", "int64", "weak Item"], ["weak Item"], "int64",
                              handles=handles), settled=binding(VALUE))


def reopen(compiler, app, path, source):
    client = LspClient([compiler, "lsp", "--stdio"], cwd=app)
    doc = dict(uri=test_uri(path))
    try:
        client.request("initialize", {"rootUri": test_uri(app), "capabilities": {}})
        client.send_notification("initialized", {})
        for version in range(1, 4):
            text = source if version != 2 else source.replace("copy Set<int64>", "copy Set<float64>")
            client.send_notification("textDocument/didOpen", {"textDocument": dict(
                doc, version=version, languageId="meo", text=text)})
            errors = client.notification("textDocument/publishDiagnostics")["params"]["diagnostics"]
            require((not errors if version != 2 else errors and "not a supported set element" in errors[0]["message"]), errors)
            client.send_notification("textDocument/didClose", {"textDocument": doc})
            require(not client.notification("textDocument/publishDiagnostics")["params"]["diagnostics"], "close")
        client.request("shutdown")
        client.send_notification("exit")
        require(client.wait_exit() == 0, client.stderr)
    finally:
        client.close()


def project(compiler, root, source):
    run(compiler, "create", "cli", "replies", cwd=root)
    app = root / "replies"
    with (app / "meo.toml").open("a") as f:
        f.write('\n[native]\nsource="bridge.h"\nheaders=["provider.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* C functions compiled separately. */\n")
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, app / name)
    path = app / "src/replies/main.meo"
    put(path, source)
    run(compiler, "check", cwd=app)
    start = time.monotonic()
    run(compiler, "build", cwd=app)
    elapsed = round((time.monotonic() - start)*1000, 2)
    require(run(compiler, "run", cwd=app) == "42", "handwritten replies")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("replies" + compiler.suffix), cwd=app) == "42", "debug replies")
    saved = published(app)
    reopen(compiler, app, path, source)
    require(saved == published(app) and path.read_text(encoding="utf8") == source, "LSP mutated project")
    print("PASS CLI, release and debug", flush=True)
    cases = [
        ("int64 dValue, c_reply", "int64 dValue, " + "".join(f"int64 p{i}, " for i in range(27)) + "c_reply", "zero to 30"),
        ("(int64, int64), bool", "(), bool", "one to 30"),
        ("(int64, int64), bool", "(" + ", ".join(["int64"]*31) + "), bool", "one to 30"),
        ("(int64, int64), bool", "(int64, int64?), bool", "cannot be nullable"),
        ("(int64, int64), bool", "(uint64, int64), bool", "handler input 1"),
        ("(int64, int64), bool", "(int64, uint64), bool", "handler input 2"),
        ("(int64, int64), bool", "(int64), bool", "named top-level"),
        ("int64 x as", "NativePtr x as", "c_reply ineligible record field Bound_Box.origin.x"),
        ("copy string,", "string,", "fixed-width"),
        ("copy List<int64>", "copy List<int64?>", "nullable value types were removed"),
        ("copy Map<int64, int64>", "copy Map<float64, int64>", "not a supported"),
        ("copy string> policyValue", "copy List<string>> policyValue", "output requires"),
        ("copy Set<int64>", "copy Set<float64>", "not a supported set element"),
        ("weak Item), int64>", "weak Item), copy string>", "require a scalar answer"),
        ("weak Item),", "weak Parent),", "matching provider class"),
        ("consult(itemOwner, otherOwner, 0", "consult(otherOwner, itemOwner, 0", "class local"),
        ("return itemView?.numberValue", "itemView?.numberValue = 1; return itemView?.numberValue", "read-only"),
        ("resultValue.x = p.y;", "yield(); resultValue.x = p.y;", "forbids waits"),
        ("return aValue < bValue;", "yield(); return aValue < bValue;", "forbids waits"),
        ("return copyValue;", "return copyValue + textValue2;", "string copies"),
        ("return copyValue;", "unsafe { settled(); } return copyValue;", "forbids unsafe"),
    ]
    diagnostics = []
    for old, new, msg in cases:
        bad = source.replace(old, new, 1)
        put(path, bad)
        lines = []
        for cmd in ("check", "build"):
            r = invoke(compiler, app, cmd)
            require(r.returncode and msg in r.stderr and saved == published(app), (new, r))
            lines.append(r.stderr.split("main.meo:", 1)[1].splitlines()[0])
        require(lines[0] == lines[1], lines)
        diagnostics.append(lines[0])
        lsp_rejection(compiler, app, path, msg, int(lines[0].split(":")[0]))
    put(path, source)
    header = app / "provider.h"
    original = header.read_text()
    for old, new in (("int slots[3]", "unsigned slots[3]"), ("int64_t x, y", "int64_t y, x"),
                     ("_Bool *", "int *"), ("const uint8_t *", "uint8_t *")):
        put(header, original.replace(old, new, 1))
        r = invoke(compiler, app, "build")
        require(r.returncode and "main.meo:" in r.stderr and saved == published(app), (new, r))
    put(header, original)
    require(run(compiler, "run", cwd=app) == "42", "repair failed")
    print("PASS diagnostics, LSP and header rollback", flush=True)
    return dict(diagnostics=diagnostics, build_ms=elapsed)


def account(compiler, root, source, sanitize):
    # Boundary-sized maps and sets run in both CLI profiles. Exercise the
    # same allocation paths with one element in each fault-injection run.
    source = source.replace("sample(9, inspect)", "sample(0, inspect)")
    put(root / "test.meo", source.split("\n", 1)[1])
    out = root / "program.c"
    start = time.monotonic()
    run(compiler, "--emit-c", "--c-header", HERE / "provider.h", root / "test.meo", out, cwd=root)
    elapsed = round((time.monotonic() - start)*1000, 2)
    bridges = len(re.findall(r"^static int meo_reply_enter_ordered_", out.read_text(), re.M))
    require(bridges == 8, bridges)
    p = SimpleNamespace(compiler=compiler, root=root)
    counts = sweep_program(p, HERE, sanitize, HERE, "42")
    require(counts["pending"] == counts["final"] == 0, counts)
    for mode, error in (("unicode", "invalid Unicode scalar"), ("overflow", "integer arithmetic error")):
        fault = subprocess.run([root / ("account" + compiler.suffix), mode], cwd=root,
                               timeout=20, text=True, capture_output=True)
        require(fault.returncode == 1 and error in fault.stderr and "pending 0" in fault.stderr
                and "final 0" in fault.stderr and "Sanitizer" not in fault.stderr, fault)
    print("PASS every allocation denied once and persistently", counts, flush=True)
    return dict(counts=counts, emit_ms=elapsed, bytes=out.stat().st_size, bridges=bridges)


def checkpoint(compiler, root, sanitize):
    out = root / "program.c"
    run(compiler, "--emit-c", "--c-header", HERE / "checkpoint.h", HERE / "checkpoint.meo", out, cwd=root)
    targets = set(re.findall(r"\bmeo_reply_invoke_ordered_\d+", out.read_text()))
    require(len(targets) == 1, targets)
    p = SimpleNamespace(compiler=compiler, root=root)
    exe, env = compile_probe(p, "checkpoint", HERE / "checkpoint.c", HERE, sanitize,
                             "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
                             "-DISOLATE_PROBE", "-DMEO_WORKERS=1", "-DTEST_INVOKE=" + targets.pop())
    result = subprocess.run([exe, "count"], env=env, cwd=root, text=True, capture_output=True, timeout=25)
    require(result.returncode == 0 and result.stdout.strip() == "42" and "final 0" in result.stderr
            and "closed=4 cancelled=2" in result.stderr and "Sanitizer" not in result.stderr, result)
    print("PASS stale and nested entry, first and second chunk cancellation with staged answer and edits, zero live bytes", flush=True)
    return dict(cancelled=2, closed=4, final=0)


def generated(compiler, root, source):
    code = ("module replies;\n" + source[source.index("exception Stop"):source.index("void main()")])
    p = Project(compiler, root, "replies", "provider.h", "provider.c",
                code.replace("int64 verify()", "public int64 verify()"))
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, p.pkg / name)
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["provider.h","bindings.h"]'))
    put(p.pkg / "VERSION", "1\n")
    functions = decisions()
    report = p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    approved = json.loads(p.approved.read_bytes())
    files, expected = render("replies", "provider.h", report, approved["contracts"])
    require(expected == rows and all((image / path).read_bytes() == data for path, data in files.items()),
            "generated files or mappings differ")
    app, output = p.consumer(image)
    require(output == ["42"], output)
    before = tree(p.out), published(app), p.approved.read_bytes()
    for symbol, key, value, error in (
            ("mixed", "inputs", ["bool", "int64", "float64", "char4"], "callback prototype"),
            ("decide", "provider", ["int32"], "provider prototype"),
            ("label", "text", {}, "UTF-8 copy"),
            ("sample", "snapshots", {}, "snapshot contract"),
            ("consult", "handles", {}, "weak ID contract")):
        broken = deepcopy(functions)
        broken[symbol]["reply"][key] = value
        p.review(broken, error=error)
        require(before == (tree(p.out), published(app), p.approved.read_bytes()), "review rollback")
    header = p.pkg / "provider.h"
    put(header, header.read_text().replace("int64_t x, y", "int64_t y, x"))
    p.generate(error="inspection changed")
    require(before == (tree(p.out), published(app), p.approved.read_bytes()), "changed nested layout published")
    print("PASS reviewed bindings, independent consumer and rollback", flush=True)
    return len(rows)


def verify(compiler, root, sanitize):
    source = (HERE / "main.meo").read_text(encoding="utf8")
    data = dict(sanitized=sanitize, leak_detection=sanitize and sys.platform == "linux")
    ref = root / ("reference" + compiler.suffix)
    units = [HERE / "reference.c", HERE / "provider.c"]
    if os.name == "nt":
        build_windows_executable(compiler, ref, units, root, [HERE], [])
    else:
        run("/usr/bin/clang", "-std=c99", *units, "-o", ref, cwd=root)
    run(ref, cwd=root)
    data["reference"] = True
    data["legacy"] = legacy_output(compiler, root)
    data["checkpoint"] = checkpoint(compiler, root, sanitize)
    data["probe"] = account(compiler, root, source, sanitize)
    data["bindings"] = generated(compiler, root / "author", source)
    data.update(project(compiler, root, source))
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="reply checks ") as directory:
        root = Path(directory).resolve()
        data = baseline(compiler, root) if args.baseline else verify(compiler, root, args.sanitize)
        if args.report:
            put(args.report, json.dumps(data, sort_keys=True, indent=2) + "\n")
