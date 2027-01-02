"""Compare direct and generated deferred workers on the installed toolchain."""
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

from tests.interop.bindings.native_author_tests import HANDLE, VALUE, VOID, binding, require
from tests.interop.bindings.native_generation_tests import Project, published, put, run, tree
from tests.interop.providers.native_call_plan_tests import account
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.providers.native_types_tests import invoke, lsp_rejection

HERE = TESTS / "interop/events/deferred165"


def project(compiler, root):
    p = Project(compiler, root, "sample", "provider.h", "provider.c", (HERE / "api.meo").read_text())
    for name in ("provider.h", "provider.c"):
        shutil.copyfile(HERE / name, p.pkg / name)
    put(p.pkg / "VERSION", "1\n")
    return p


def direct(compiler, root):
    p = project(compiler, root)
    for name in ("manual.c", "manual.h"):
        shutil.copyfile(HERE / name, p.pkg / name)
    put(p.pkg / "bindings.h", "/* declarations in manual.h */\n")
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["manual.h"]')
        .replace('units=["bindings.c"', 'units=["manual.c"'))
    path = p.pkg / "src/sample/api.meo"
    source = (HERE / "direct.meo").read_text() + path.read_text().split("\n", 1)[1]
    put(path, source)
    app, output = p.consumer(p.pkg)
    require(output == ["42"], output)
    saved = published(app)
    path = app.parent / "sample/src/sample/api.meo"
    for signature, args, message in (
        ("c_in Port aValue, c_in Port bValue", "port, port", "distinct resource owners"),
        ("c_inout uint8 errValue, int64 capacityValue", "dataOwner", "distinct strong local NativeBuffer"),
        ("c_inout Port aValue", "port", "c_inout uint8 and int64 for error data"),
    ):
        bad = source.replace("c_in Port ownerValue, NativePtr contextValue", signature)
        bad = bad.replace("work, port, -1", f"work, {args}, -1")
        put(path, bad)
        line = next(i for i, row in enumerate(bad.splitlines(), 1) if "runAsync" in row)
        for cmd in ("check", "build"):
            r = invoke(compiler, app, cmd)
            require(r.returncode and message in r.stderr and f"api.meo:{line}:" in r.stderr and
                    saved == published(app), r)
        lsp_rejection(compiler, app, path, message, line)
    for bad, error in (
        (source.replace("if (dataOwner.runAsync(work, port", "port.close();\n        if (dataOwner.runAsync(work, port"),
         "is closed"),
        (source.replace("if (dataOwner.runAsync(work, port",
                        "own NativeResource next = new NativeResource(null, closePort);\n"
                        "        next = transfer port;\n        if (dataOwner.runAsync(work, port"),
         "was transferred"),
        (source.replace("public int64 verify()", "int64 borrowed(weak NativeBuffer dataView)")
               .replace("own NativeBuffer dataOwner = new NativeBuffer(4);", "").replace("dataOwner", "dataView") +
         "\npublic int64 verify() { own NativeBuffer dataOwner = new NativeBuffer(4); return borrowed(dataOwner); }\n",
         "scoped NativeBuffer"),
    ):
        put(path, bad)
        line = next(i for i, row in enumerate(bad.splitlines(), 1) if "runAsync" in row)
        for cmd in ("check", "build"):
            r = invoke(compiler, app, cmd)
            require(r.returncode and error in r.stderr and saved == published(app), (error, r))
        lsp_rejection(compiler, app, path, error, line)
    # The release contract must survive each transfer before worker analysis.
    moved = source.replace("public int64 verify()", """
NativeResource<closePort> acquirePort() {
    unsafe {
        own NativeResource newOwner = new NativeResource(openPort(0), closePort);
        return transfer newOwner;
    }
}
class PortBox {
    embed NativeResource<closePort> portChild;
    constructor() { unsafe { this.portChild = transfer acquirePort(); } }
    NativeResource<closePort> take() { unsafe { return transfer this?.portChild; } }
}
public int64 verify()""").replace(
        "own NativeResource port = new NativeResource(openPort(0), closePort);",
        """own PortBox boxOwner = new PortBox();
        own NativeResource port = new NativeResource(transfer boxOwner.take());""")
    for origin in ("boxOwner.take()", "boxOwner.portChild", "acquirePort()"):
        put(path, moved.replace("transfer boxOwner.take()", "transfer " + origin))
        run(compiler, "check", cwd=app)
        require(run(compiler, "run", cwd=app).splitlines() == ["42"], origin)
    saved = published(app)
    bad = moved.replace("c_in Port ownerValue", "c_in uint8 ownerValue")
    put(path, bad)
    line = next(i for i, row in enumerate(bad.splitlines(), 1) if "runAsync" in row)
    for cmd in ("check", "build"):
        r = invoke(compiler, app, cmd)
        require(r.returncode and "resource does not match the adapter pointer" in r.stderr and
                f"api.meo:{line}:" in r.stderr and saved == published(app), r)
    put(path, source)
    lifecycle(p, app, False)
    print("PASS handwritten worker", flush=True)


def lifecycle(p, app, generated):
    path = app.parent / "sample/src/sample/api.meo"
    main = app / "src/consumer/main.meo"
    tests = ["lifecycle"] + (["directions"] if generated else [])
    put(path, path.read_text() + "".join("\n" + (HERE / (name + ".meo")).read_text() for name in tests))
    put(main, main.read_text().replace("print(api.verify());", "print(api.verify()); " +
                                       " ".join(f"print(api.{name}());" for name in tests)))
    output = run(p.compiler, "run", cwd=app).splitlines()
    require(output == ["42"] * (1 + len(tests)), output)
    run(p.compiler, "build", "--debug", cwd=app)
    debug = app / "build/debug" / ("consumer" + p.compiler.suffix)
    require(run(debug, cwd=app).splitlines() == output, "debug lifecycle")


def decisions():
    hooks = dict(submit="submitSlot", step="nextSlot", cancel="cancelSlot",
                 drain="drainSlot", retire="retireSlot")
    decisions = dict(openPort=binding(dict(kind="owned", nullable=True, release="closePort",
                                          transfer="nonnull"), VALUE, errors="null"),
                     closePort=binding(VOID, dict(kind="release", nullable=False)),
                     samplePort=binding(VALUE, dict(HANDLE, direction="in")),
                     waitingPort=binding(VALUE), releasedPorts=binding(VALUE),
                     reserveSlot=dict(worker=dict(hooks, limit=16, alignment=8, steps=4096,
                                                  final_access="drain-return",
                                                  workers=dict(work="inout", sendBytes="in",
                                                               receiveBytes="out", nativeOnly="native"))))
    decisions.update({name: dict(worker_for="reserveSlot") for name in hooks.values()})
    return decisions


def generate(compiler, root, sanitize):
    p = project(compiler, root)
    functions = decisions()
    p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    app, output = p.consumer(image)
    require(output == ["42"], output)
    lifecycle(p, app, True)
    print("PASS generated worker", flush=True)
    exe, env = compile_probe(p, "reference", HERE / "reference.c", image, sanitize)
    ref = subprocess.run([exe], env=env, cwd=p.root, text=True, capture_output=True, timeout=15)
    require(ref.returncode == 0 and not ref.stderr, ref)
    traces = {k: int(v) for k, v in re.findall(r"(\w+) (\d+)", ref.stdout)}
    print("PASS direct/generated traces", traces, flush=True)
    saved = tree(p.out)
    for key, value, error in (("final_access", "notify", "drain must guarantee"),
                              ("alignment", 3, "power of two"), ("steps", 0, "positive bounded"),
                              ("limit", True, "positive bounded"),
                              ("workers", {"work": "retain"}, "unknown worker direction")):
        bad = deepcopy(functions)
        bad["reserveSlot"]["worker"][key] = value
        p.review(bad, error=error)
        require(tree(p.out) == saved, error)
    # Exercise cancellation at shutdown under the allocation and async registry probes.
    declarations = (image / "src/sample/bindings.meo").read_text().split("\n", 1)[1]
    hold = (HERE / "lifecycle.meo").read_text().split("public int64")[0]
    put(root / "shutdown.meo", declarations + hold + """
void main() {
    own Task<void> ownerData = async { holdPort(); };
    unsafe {
        int64 tries = 0;
        while (waitingPort() == 0 && tries < 50000) { yield(); tries = tries + 1; }
    }
}
""")
    run(compiler, "--emit-c", "--c-header", image / "bindings.h", root / "shutdown.meo",
        root / "program.c", cwd=root)
    exe, env = compile_probe(p, "shutdown", HERE / "account.c", image, sanitize,
                             "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                             "-DISOLATE_PROBE", "-DMEO_WORKERS=1", "-DVERIFY_CANCEL")
    shutdown = subprocess.run([exe], env=env, cwd=root, text=True, capture_output=True, timeout=15)
    require(shutdown.returncode == 0 and "final 0" in shutdown.stderr and
            "owners 1 releases 1 pending 0" in shutdown.stderr, shutdown)
    counts = account(p, image, sanitize, HERE)
    print("PASS accounting", counts, flush=True)
    return dict(accounting=counts, traces=traces, sanitized=sanitize)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="native workers ") as folder:
        work = Path(folder).resolve()
        direct(compiler, work / "direct")
        result = generate(compiler, work / "author", args.sanitize)
        if args.report:
            put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")
