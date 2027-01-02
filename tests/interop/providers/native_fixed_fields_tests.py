"""Verify direct C record array fields, rejection, publication and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import shutil
import subprocess
import tempfile
from types import SimpleNamespace

from tests.interop.bindings.native_author_tests import VOID, binding, require
from tests.interop.providers.native_call_plan_tests import account, sweep_program
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.bindings.native_generation_tests import Project, published, put, run, tree
from tests.interop.providers.native_types_tests import invoke, lsp_rejection

HERE = TESTS / "interop/bindings/fixed164b"


def diagnostics(compiler, app, path, source):
    saved = published(app)
    rejected = [
        ("c_int[3]", "c_int[]", "positive representable"),
        ("c_int[3]", "c_int[0]", "positive representable"),
        ("c_int[3]", "c_int[-1]", "positive representable"),
        ("c_int[3]", "c_int[18446744073709551616]", "positive representable"),
        ("c_int[3]", "c_int[3][2]", "multidimensional"),
        ("c_int[3]", "float64[3]", "uint8 or c_int"),
        ("c_int[3]", "NativePtr[3]", "uint8 or c_int"),
        ("Local();", "Local(1);", "zero-argument construction"),
        ("packetValue.slotsValue[position()]", "packetValue.slotsValue", "requires an index"),
        ("number();", "packetValue.slotsValue;", "requires an index"),
        ("packetValue.slotsValue[position()]", "packetValue.slotsValue[true]", "expected int64"),
        ("packetValue.slotsValue[position()]", "Local().slotsValue[1]", "mutable record"),
        ("packetValue.slotsValue[position()]", "packetValue.slotsValue[1][0]", "managed object"),
        ("number();", "true;", "expected int64"),
    ]
    lines = []
    for old, new, error in rejected:
        bad = source.replace(old, new, 1)
        line = source[:source.index(old)].count("\n") + 1
        put(path, bad)
        for command in ("check", "build"):
            r = invoke(compiler, app, command)
            require(r.returncode and error in r.stderr and f"main.meo:{line}:" in r.stderr and
                    published(app) == saved, (new, r))
        lsp_rejection(compiler, app, path, error, line)
        lines.append(line)
    put(path, source)
    print("PASS check/build/LSP", lines, flush=True)
    header = app / "vendor.h"
    original = header.read_text()
    for old, new in (("int slots[3]", "int slots[4]"), ("int slots[3]", "unsigned int slots[3]"),
                     ("int slots[3]", "int *slots"), ("uint8_t bytes[4]", "uint8_t bytes[2][2]"),
                     ("uint8_t bytes[4]", "const uint8_t bytes[4]"),
                     ("uint8_t bytes[4]", "uint8_t bytes[3]")):
        put(header, original.replace(old, new))
        r = invoke(compiler, app, "build")
        line = 4 if "bytes" in old else 5
        require(r.returncode and "C header signature validation failed" in r.stderr and
                f"main.meo:{line}:" in r.stderr and published(app) == saved, (new, r))
    put(header, original)
    require(run(compiler, "run", cwd=app) == "42", "repair")
    print("PASS six target header drifts and rollback", flush=True)
    return lines


def direct(compiler, root, sanitize):
    run(compiler, "create", "cli", "direct", cwd=root)
    app = root / "direct"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["vendor.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* Independent native provider. */\n")
    for name in ("vendor.h", "provider.c"):
        shutil.copyfile(HERE / name, app / name)
    path = app / "src/direct/main.meo"
    source = (HERE / "direct.meo").read_text()
    put(path, source)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "direct")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("direct" + compiler.suffix), cwd=app) == "42", "debug")
    print("PASS direct release/debug by-value, inout, order and unwind", flush=True)
    named = source.replace('extern "C" struct Local', 'final int64 countValue = 1 + 2;\nextern "C" struct Local').replace("c_int[3]", "c_int[countValue]")
    put(path, named)
    require(run(compiler, "run", cwd=app) == "42", "named bound")
    put(path, source.replace("Envelope boxValue = Envelope", "final Envelope boxValue = Envelope"))
    for action in ("check", "build"):
        denied = invoke(compiler, app, action)
        require(denied.returncode and "final" in denied.stderr, denied)
    put(path, source)
    lines = diagnostics(compiler, app, path, source)
    p = SimpleNamespace(root=root, compiler=compiler)
    def emit(program):
        put(root / "probe.meo", program.split("\n", 1)[1])
        run(compiler, "--emit-c", "--c-header", app / "vendor.h", root / "probe.meo",
            root / "program.c", cwd=root)

    for i, (before, after, error) in enumerate((
            ("position()]", "-1]", "native array index out of bounds"),
            ("packetValue.bytesValue[0]", "packetValue.bytesValue[4]", "native array index out of bounds"),
            ("number();", "2147483648;", "c_int field out of range"))):
        emit(source.replace(before, after, 1))
        exe, env = compile_probe(p, "failure" + str(i), HERE / "account.c", app, sanitize,
                                 "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DISOLATE_PROBE")
        r = subprocess.run([exe], env=env, cwd=root, text=True, capture_output=True, timeout=15)
        require(r.returncode == 1 and error in r.stderr and "final 0" in r.stderr and
                "owners 1 releases 1 pending 0" in r.stderr and "Sanitizer" not in r.stderr, r)
    emit(source)
    counts = sweep_program(p, app, sanitize, HERE, "42")
    require(counts["owners"] == 1, counts)
    print("PASS bounds, narrowing and allocation failures", counts, flush=True)
    return dict(accounting=counts, diagnostic_lines=lines, sanitized=sanitize)


def generate(compiler, root, sanitize):
    p = Project(compiler, root, "sample", "vendor.h", "provider.c", (HERE / "api.meo").read_text())
    for name in ("vendor.h", "provider.c"):
        shutil.copyfile(HERE / name, p.pkg / name)
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["vendor.h","bindings.h"]'))
    put(p.pkg / "VERSION", "1.0\n")
    record = dict(kind="record")
    functions = dict(shift=binding(record, record),
                     ticket=binding(dict(kind="owned", nullable=True, release="dropTicket",
                                         transfer="nonnull"), errors="null"),
                     dropTicket=binding(VOID, dict(kind="release", nullable=False)))
    report = p.inspect(functions)
    packet = report["discovery"]["api"]["struct Packet"]
    p.review(functions)
    image, rows = p.generate()
    declarations = (image / "src/sample/bindings.meo").read_text()
    require(rows["shift"]["outcome"] == "direct binding" and "uint8[4] bytesValue" in declarations
            and "c_int[3] slotsValue" in declarations, (rows, declarations, packet))
    app, output = p.consumer(image)
    require(output == ["42"], output)
    run(compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + compiler.suffix)
    require(run(debug, cwd=app) == "42", "debug binding")
    saved = tree(p.out), published(app)
    header = p.pkg / "vendor.h"
    put(header, header.read_text().replace("bytes[4]", "bytes[3]"))
    p.generate(error="inspection changed")
    require(saved == (tree(p.out), published(app)), "stale bound modified the published package")
    counts = account(p, image, sanitize, HERE, image / "vendor.h")
    print("PASS direct generation, publication and cleanup", counts, flush=True)
    return dict(accounting=counts, layout=packet["layout"], target=report["target"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="native fields ") as folder:
        work = Path(folder).resolve()
        result = direct(compiler, work, args.sanitize)
        result["generated"] = generate(compiler, work / "author", args.sanitize)
        if args.report:
            put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")
