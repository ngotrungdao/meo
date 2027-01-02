"""Direct C imports, target facts and reviewed adapters against one pinned provider."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
from copy import deepcopy
import json
import re
import shutil
import subprocess
import tempfile

from tests.interop.bindings.native_author_tests import VALUE, VOID, HANDLE, binding, require
from tests.interop.bindings.native_generation_tests import Project, published, put, run, tree
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.providers.native_call_plan_tests import account, sweep_program
from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.lsp.lsp_feature_tests import test_uri
from native_bindings import plan
from native_contracts import expand

HERE = TESTS / "interop/bindings/types164"


def invoke(compiler, app, *args):
    return subprocess.run([compiler, *args], cwd=app, capture_output=True,
                          text=True, timeout=120)


def lsp_rejection(compiler, app, path, expected, line):
    client = LspClient([compiler, "lsp", "--stdio"], cwd=app)
    try:
        uri = test_uri(path)
        client.request("initialize", {"rootUri": test_uri(app), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {"textDocument": dict(
            uri=uri, version=1, languageId="meo", text=path.read_text())})
        result = client.notification("textDocument/publishDiagnostics",
                                     lambda m: m["params"]["uri"] == uri)
        errors = result["params"]["diagnostics"]
        require(errors and expected in errors[0]["message"] and
                errors[0]["range"]["start"]["line"] == line - 1, errors)
        client.request("shutdown")
        client.send_notification("exit")
        require(client.wait_exit() == 0, client.stderr)
    finally:
        client.close()


def direct(compiler, root):
    run(compiler, "create", "cli", "direct", cwd=root)
    app = root / "direct"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["vendor.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* Separate provider. */\n")
    for name in ("vendor.h", "provider.c"):
        shutil.copyfile(HERE / name, app / name)
    path = app / "src/direct/main.meo"
    program = (HERE / "direct.meo").read_text()
    put(path, program)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    expected = ["42", "40", "42", "0", "1", "1"]
    require(run(compiler, "run", cwd=app).splitlines() == expected, "direct calls")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("direct" + compiler.suffix),
                cwd=app).splitlines() == expected, "debug direct calls")
    saved = published(app)
    h = app / "vendor.h"
    header = h.read_text()
    spans = {}
    for record, field, before, after in (
            ("Point", "xValue", "Coordinate x;", "Coordinate missing;"),
            ("Point", "xValue", "Coordinate x;", "unsigned int x;"),
            ("Point", "xValue", "Coordinate x; unsigned int y;", "unsigned int y; Coordinate x;"),
            ("LocalPair", "deltaValue", "int delta;", "int missing;"),
            ("LocalPair", "deltaValue", "int delta;", "unsigned int delta;"),
            ("LocalPair", "firstValue", "struct Point first; int delta;", "int delta; struct Point first;"),
            ("Point", "", "unsigned int y;", "unsigned int y; int extra;"),
            ("LocalPair", "", "int delta;", "int delta; int extra;")):
        put(h, header.replace(before, after))
        result = invoke(compiler, app, "build")
        require(result.returncode and "C header signature validation failed" in result.stderr
                and saved == published(app), result)
        line = next(i for i, row in enumerate(program.splitlines(), 1)
                    if (field or "struct " + record) in row)
        match = re.search(r"main\.meo:(\d+):\d+: (?:fatal )?error:", result.stderr)
        spans[record + " " + after] = int(match[1]) if match else None
        require(match and int(match[1]) == line, (line, result.stderr[:700]))
    put(h, header)
    print("PASS direct calls and header rollback", spans, flush=True)
    for original, replacement, message in (
            ("c_int xValue", "int32[3] xValue", "C struct array fields require uint8 or c_int elements"),
            ("int64 later()", 'extern "C" c_short other() as "invocations";\nint64 later()',
             "conflicting external declarations"),
            ("boxValue, boxValue, 65", "pairValue, boxValue, 65", "C pointer argument requires a matching non-null local")):
        put(path, program.replace(original, replacement))
        first = None
        for cmd in ("check", "build"):
            r = invoke(compiler, app, cmd)
            require(r.returncode and "main.meo:" in r.stderr and message in r.stderr and
                    saved == published(app), r)
            line = r.stderr.splitlines()[0]
            if first is None:
                first = line
            require(first == line, (first, line))
        line = next(i for i, text in enumerate(path.read_text().splitlines(), 1)
                    if replacement.splitlines()[0] in text)
        require(f"main.meo:{line}:" in first, first)
        lsp_rejection(compiler, app, path, message, line)
        print("PASS check/build/LSP", message, flush=True)
    for code, message in ((32768, "c_short argument out of range"), (-1, "invalid Unicode scalar")):
        put(path, program.replace("boxValue, 65", f"boxValue, {code}"))
        run(compiler, "run", cwd=app, error=message)
    put(path, program)
    require(run(compiler, "run", cwd=app).splitlines() == expected, "repaired direct project")
    return spans

def decisions():
    access = []
    for name, path, tag in (("Slot", ["part", "slots"], {}), ("Level", ["part", "level"], {}),
                            ("Number", ["data", "number"], dict(tag="kind", equals=2))):
        for prefix, mode in (("read", "get"), ("write", "set")):
            access.append(dict(parameter=0, name=prefix + name, path=path, mode=mode, **tag))
    rec = dict(kind="record")
    buf = dict(kind="buffer", nullable=False, direction="in", owner="caller", retention="borrow",
               storage="scoped", units="elements", capacity=dict(parameter=1), release="return")
    return dict(
        shift=binding(rec, rec), total=binding(VALUE, buf, VALUE),
        acquire=binding(dict(kind="owned", nullable=True, release="dispose", transfer="nonnull"),
                        VALUE, errors="null"),
        dispose=binding(VOID, dict(kind="release", nullable=False)),
        inspectCell=binding(VALUE, dict(HANDLE, direction="in", nullable=True)),
        touch=dict(binding(VALUE, HANDLE), accessors=access),
        measure=binding(VALUE, VALUE, dict(kind="output", nullable=False, commit="zero"), errors="nonzero"),
        twice=binding(VALUE, VALUE),
        ADD_ONE=dict(binding(VALUE, VALUE), name="addOne", macro=dict(result="int", parameters=["int"])),
        formatValue=dict(binding(VALUE, VALUE, VALUE, VALUE),
                         variadic=dict(format="%d %u %.1f", arguments=["short", "unsigned int", "float"])),
        graph=dict(exclude="unbounded pointer graph with no release policy"),
        packedSum=dict(manual="provider must unpack the non-natural record layout"))


def generate(compiler, root, sanitize=False):
    p = Project(compiler, root, "sample", "vendor.h", "provider.c", (HERE / "api.meo").read_text())
    for name in ("vendor.h", "provider.c"):
        shutil.copyfile(HERE / name, p.pkg / name)
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["vendor.h","bindings.h"]'))
    put(p.pkg / "VERSION", "1.0\n")
    functions = decisions()
    report = p.inspect(functions)
    api = report["discovery"]["api"]
    facts_check(report, functions)
    p.review(functions)
    image, rows = p.generate()
    print("PASS package generation", flush=True)
    exe, env = compile_probe(p, "reference", HERE / "reference.c", image, sanitize)
    facts = list(map(int, run(exe, cwd=root, env=env).split()))
    layouts = {k: v["layout"] for k, v in api.items() if "layout" in v}
    pair, cell = layouts["struct Pair"], layouts["struct Cell"]
    packed, enum = layouts["struct PackedRow"], api["enum Choice"]
    require(facts == [pair["size_bits"] // 8, pair["alignment_bits"] // 8, pair["offsets_bits"][1] // 8,
                      layouts["struct Part"]["size_bits"] // 8, cell["size_bits"] // 8,
                      cell["offsets_bits"][2] // 8, packed["size_bits"] // 8, packed["offsets_bits"][1] // 8,
                      enum["bytes"], int(enum["representation"] == "int"), 8, 4], (facts, layouts))
    print("PASS native caller", facts, flush=True)
    app, lines = p.consumer(image)
    require(lines == ["42"], lines)
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("consumer" + compiler.suffix), cwd=app) == "42", "debug")
    print("PASS generated client", flush=True)
    previous = tree(p.out), published(app)
    h = p.pkg / "vendor.h"
    original = h.read_text()
    for old, new in (("Coordinate x", "unsigned int x"), ("push, 1", "push, 2"),
                     ("NUMBER = 2", "NUMBER = 3"), ("slots[3]", "slots[4]")):
        put(h, original.replace(old, new))
        p.generate(error="inspection changed")
        require(previous == (tree(p.out), published(app)), f"changed artifacts after {new}")
    put(h, original)
    require(run(app / "build" / ("consumer" + compiler.suffix), cwd=app) == "42", "rollback")
    print("PASS header, packing, tag and bound invalidation", flush=True)
    header = root / "probe.h"
    put(header, "".join(f'#include "{(image / h).as_posix()}"\n' for h in ("vendor.h", "bindings.h")))
    direct_source = (HERE / "direct.meo").read_text().split("\n", 1)[1]
    put(root / "direct.meo", direct_source)
    run(compiler, "--emit-c", "--c-header", image / "vendor.h", root / "direct.meo",
        root / "program.c", cwd=root)
    raw = sweep_program(p, image, sanitize, HERE, "42\n40\n42\n0\n1\n1", "-DDIRECT_TYPES_PROBE")
    ledger = account(p, image, sanitize, HERE, header)
    require(ledger["owners"] == 2 and raw["owners"] == 0, (raw, ledger))
    print("PASS allocation failures", raw, ledger, flush=True)
    outcomes = {k: {n: r[n] for n in ("source", "outcome", "reason") if n in r} for k, r in rows.items()}
    require(sum(r["outcome"] == "direct binding" for r in rows.values()) == 6 and
            sum(r["outcome"] == "generated adapter" for r in rows.values()) == 4
            and len(rows["touch"]["accessors"]) == 6, rows)
    return dict(target=report["target"], ledger=ledger, handwritten=raw, reference=facts, outcomes=outcomes,
                sanitized=sanitize, inputs=tree(HERE), package=tree(image), tools=report["tools"])

def facts_check(report, functions):
    api = report["discovery"]["api"]
    part = api["struct Part"]["fields"]
    array = api["total"]["parameters"][0]
    require(api["struct Point"]["fields"][0]["type"]["typedefs"] == ["Coordinate", "Number"]
            and array["declared"]["array_bounds"] == [None] and array["adjusted"] == "const int *"
            and array["qualifiers"] == [{"depth": 1, "qualifiers": "const"}]
            and api["Selection"]["type"]["enum_abi"]["representation"] == "int"
            and api["shift"]["convention"] == "cdecl" and api["formatValue"]["variadic"]
            and part[0]["type"]["array_bounds"] == [3] and part[1]["width_bits"] == 3
            and part[1]["storage_bits"] == 32 and api["struct PackedRow"]["attributes"]
            and api["struct Tail"]["fields"][1]["type"]["array_bounds"] == [None], (array, part))
    for symbol, change, expected in (
            ("formatValue", lambda x: x["variadic"].update(format="%s"), "format"),
            ("formatValue", lambda x: x["variadic"].update(arguments=["short"]), "format"),
            ("inspectCell", lambda x: x["parameters"][0].update(direction="inout"), "const"),
            ("acquire", lambda x: x["result"].update(release="touch"), "reviewed release"),
            ("touch", lambda x: x["accessors"][-1].pop("equals"), "tag"),
            ("touch", lambda x: x["accessors"][0].update(path=["part", "unknown"]), "missing field"),
            ("packedSum", lambda x: (x.clear(), x.update(binding(VALUE, dict(kind="record")))), "unpacked"),
            ("graph", lambda x: (x.clear(), x.update(binding(VOID, HANDLE))), "pointer depth")):
        bad = deepcopy(functions)
        change(bad[symbol])
        try:
            merged = expand(report, dict(schema=1, inspection=report["inspection"], functions=bad, rules={}))
            result = plan(report, merged)[symbol]
            require(result["outcome"] == "rejection" and expected in result["reason"], result)
        except ValueError as error:
            require(expected in str(error) and "vendor.h:" in str(error), str(error))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="native types ") as folder:
        work = Path(folder).resolve()
        spans = direct(compiler, work)
        result = generate(compiler, work / "author", args.sanitize)
        result["diagnostic_lines"] = spans
        if args.report:
            put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")
