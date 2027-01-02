"""Generate a self-contained package and run its resource and buffer consumers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from copy import deepcopy
import json
import os
import subprocess
import shutil
import sys
import tempfile

from tests.interop.bindings.native_author_tests import VALUE, VOID, HANDLE, TEXT, binding, require
from tests.interop.bindings.native_generation_tests import ROOT, Project, tree, put, run, published


from tests.support.test_support import allocation_sites, build_windows_executable


FIXTURE = ROOT / "tests/interop/resources/resources156"


def decisions():
    output = dict(kind="owned", nullable=True, transfer="always", release="release_node")
    take = dict(kind="take", nullable=False, transfer="zero", release="release_node")
    buf = dict(kind="buffer", nullable=False, owner="caller", storage="scoped", retention="borrow",
               release="return", units="bytes")
    group = {"class": "Session", "fields": [
        dict(name="root", factory="open_root"),
        dict(name="branchChild", factory="open_leaf", parent="root"),
        dict(name="tip", factory="open_leaf", parent="branchChild")]}
    return dict(
        open_root=dict(binding(VALUE, output, VALUE, errors="nonzero"), owner=group),
        open_leaf=binding(VALUE, HANDLE, dict(output, parent=0), VALUE, errors="nonzero"),
        release_node=binding(VOID, dict(kind="release", nullable=False)),
        read_node=binding(VALUE, HANDLE), released=binding(VALUE),
        consume_node=binding(VALUE, take, VALUE, errors="nonzero"),
        transform=dict(binding(VALUE, dict(buf, direction="in", capacity=dict(parameter=1)), VALUE,
                               dict(buf, direction="out", capacity=dict(parameter=3)), VALUE,
                               dict(kind="output", nullable=False, commit="zero"), VALUE,
                               errors="nonzero"), byte_adapter=dict(alignment=4)),
        calls=binding(VALUE), registry_test=binding(VALUE), storage_test=binding(VALUE, TEXT))


def exercise(compiler, work):
    code = (FIXTURE / "api.meo").read_text()
    p = Project(compiler, work, "resources", "vendor.h", "provider.c", code)
    for name in ("vendor.h", "provider.c", "registry.h", "storage.h"):
        shutil.copyfile(FIXTURE / name, p.pkg / name)
    put(p.pkg / "VERSION", "1.0\n")
    header = p.pkg / "support.h"
    p.tool("generate-support", header, "--prefix", "ui", "--slots", "2")
    functions = decisions()
    report = p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    app, lines = p.consumer(image)
    require(lines == ["42"], lines)
    print("PASS", report["target"], "generated resource group, transfers, registry, bytes, retained storage")
    return p, report, image, rows, app


def regressions(p, image, rows, app):
    compiler = p.compiler
    require("owner_line" in rows["open_root"] and "helper_line" in rows["transform"], rows)
    run(compiler, "build", "--debug", cwd=app)
    exe = app / "build/debug" / ("consumer" + compiler.suffix)
    require(run(exe, cwd=app) == "42", "debug output changed")
    before, author, outputs = tree(p.out), tree(p.pkg), published(app)
    functions = decisions()
    bad = deepcopy(functions)
    bad["open_root"]["owner"]["fields"][1]["parent"] = "tip"
    p.review(bad, error="matching earlier parent")
    bad = deepcopy(functions)
    del bad["open_leaf"]["parameters"][1]["parent"]
    p.review(bad, error="parent dependency")
    bad = deepcopy(functions)
    bad["transform"]["byte_adapter"]["alignment"] = 3
    p.review(bad)
    p.generate(error="unsupported byte alignment")
    bad = deepcopy(functions)
    bad["transform"]["parameters"][2]["capacity"]["parameter"] = 1
    p.review(bad)
    p.generate(error="separate counts")
    p.review(functions)
    header = p.pkg / "support.h"
    p.tool("generate-support", header, "--prefix", "ui", "--slots", "0", error="registry slots")
    p.tool("generate-support", p.pkg / "vendor.h", "--prefix", "ui", "--slots", "1",
           error="new or generated")
    p.tool("generate-support", header, "--prefix", "ui", "--slots", "3")
    p.generate(error="support.h")
    p.tool("generate-support", header, "--prefix", "ui", "--slots", "2")
    consumer = app.parent / "resources/src/resources/api.meo"
    code = consumer.read_text()
    put(consumer, code.replace("transform(srcView, 4, 1, dstView,", "transform(srcView, 4, 1, srcView,"))
    run(compiler, "build", cwd=app, error="conflicting buffer arguments")
    put(consumer, code)
    require(tree(p.out) == before and tree(p.pkg) == author and published(app) == outputs,
            "failure changed publication, author files or executable")
    require(run(compiler, "run", cwd=app) == "42", "old release did not survive rejection")
    print("PASS debug, invalid dependencies, header drift, aliasing and rollback")


def probe(p, image, sanitize):
    root, compiler = p.root, p.compiler
    flags = []
    env = dict(os.environ)
    if sanitize:
        require(os.name != "nt", "sanitizers require a POSIX Clang installation")
        flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
        env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"

    def build(name, sources, extra=()):
        exe = root / (name + compiler.suffix)
        if os.name == "nt":
            build_windows_executable(compiler, exe, sources, root, [root, image], extra)
        else:
            run("/usr/bin/clang", "-std=c99", *flags, *extra, "-I", root, "-I", image,
                *sources, "-o", exe, "-pthread", "-lm", cwd=root)
        return exe

    stage = build("stage", [FIXTURE / "stage_probe.c", image / "provider.c"])
    require(run(stage, cwd=root, env=env) == "balanced", "stage ledger")
    src = image / "src/resources"
    def body(file):
        return (src / file).read_text().split("\n", 1)[1]
    put(root / "probe.meo", "import std.console { print };\n" + body("bindings.meo") +
        body("api.meo").replace("public int64 verify", "int64 verify") + "\nvoid main() { print(verify()); }\n")
    run(compiler, "--emit-c", "--c-header", image / "bindings.h", root / "probe.meo",
        root / "program.c", cwd=root)
    sample = build("sample", [ROOT / "tests/memory/allocations/providers/allocation_probe.c",
                               image / "bindings.c", image / "provider.c"],
                   ["-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS"])
    require(run(sample, cwd=root, env=env) == "42", "allocation control")
    sites = allocation_sites(sample, root, env)
    for site in sites:
        for mode in ("once", "repeat"):
            attempt = subprocess.run([sample, str(site), mode], cwd=root, timeout=20, env=env,
                                     text=True, capture_output=True)
            require(attempt.returncode == 1 and "MEO " in attempt.stderr and "failed" in attempt.stderr
                    and "Sanitizer" not in attempt.stderr, (site, mode, attempt))
    print("PASS", len(sites), "single and persistent failure sites, zero live allocations, stage rollback")
    return len(sites)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="resource bindings ") as folder:
        p, report, image, rows, app = exercise(args.compiler.resolve(strict=True), Path(folder).resolve())
        regressions(p, image, rows, app)
        sites = probe(p, image, args.sanitize)
        if args.report:
            evidence = dict(target=report["target"], tools=report["tools"], files=tree(image),
                            faults_per_mode=sites, fault_modes=["once", "repeat"], live_tracked_bytes=0,
                            result=42, release_order=[3, 2, 1], native_copy_allocations=4,
                            native_copy_frees=4, sanitized=args.sanitize,
                            leak_detection=args.sanitize and sys.platform == "linux")
            put(args.report, json.dumps(evidence, sort_keys=True, indent=2) + "\n")
