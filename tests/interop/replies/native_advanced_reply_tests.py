"""Phase 18. Compare a frozen compiler and the candidate on real CLI projects."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import sys
import tempfile
import time

from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_generation_tests import Project, put, run, tree, published
from tests.interop.providers.native_types_tests import invoke, lsp_rejection
from native_bindings import render


def arity(seeds, inputs):
    args = [f"int64 p{i}" for i in range(seeds)]
    args.append("c_reply<(" + ", ".join(["int64"]*inputs) + "), int64> handlerValue")
    formals = ", ".join(f"int64 iValue{i}" for i in range(inputs))
    total = " + ".join(f"iValue{i}" for i in range(inputs))
    values = ", ".join([str(i) for i in range(seeds)] + ["sumInputs"])
    return f"""module boundary;
extern "C" int64 callPolicy({', '.join(args)});
int64 sumInputs({formals}) {{ return {total}; }}
void main() {{ unsafe {{ callPolicy({values}); }} }}
"""


def rejected(compiler, app, path, text, expected):
    before = published(app)
    put(path, text)
    lines = []
    for action in ("check", "build"):
        p = invoke(compiler, app, action)
        require(p.returncode and expected in p.stderr and "main.meo:" in p.stderr, (expected, p))
        lines.append(p.stderr.split("main.meo:", 1)[1].splitlines()[0])
        require(published(app) == before, "failed operation changed published output")
    require(lines[0] == lines[1], lines)
    lsp_rejection(compiler, app, path, expected, int(lines[0].split(":")[0]))
    require(published(app) == before, "LSP changed published output")
    return lines[0]


def boundary(compiler, root, baseline):
    run(compiler, "create", "cli", "boundary", cwd=root)
    app = root / "boundary"
    path = app / "src/boundary/main.meo"
    start = time.monotonic()
    run(compiler, "build", cwd=app)
    result = dict(starter_ms=round((time.monotonic()-start)*1000, 2))
    cases = [(5, 1, "zero to four"), (1, 5, "one to four")] if baseline else [
        (31, 1, "provider"), (1, 31, "inputs")]
    for seeds, inputs, expected in cases:
        result[f"p{seeds}_i{inputs}"] = rejected(compiler, app, path, arity(seeds, inputs), expected)
    if not baseline:
        # Both prototypes have exactly 32 physical arguments. Reverse the
        # last two values in C and give the last parameter a distinct weight.
        arguments = ", ".join(f"int64_t a{i}" for i in range(30))
        forward = ", ".join(f"a{i}" for i in [*range(28), 29, 28])
        callback = ", ".join(["uint64_t"] + ["int64_t"]*30 + ["int64_t *"])
        with (app / "meo.toml").open("a") as f:
            f.write('\n[native]\nsource="bridge.h"\n')
        put(app / "bridge.h", f"""#include <stdint.h>
int64_t callPolicy({arguments}, int (*cb)({callback}), uint64_t ticket) {{
    int64_t answer = -1;
    return cb(ticket, {forward}, &answer) ? -1 : answer;
}}
""")
        valid = arity(30, 30).replace("module boundary;", "module boundary; import std.console { print };")
        require(valid.count("iValue29;") == 1, valid)
        valid = valid.replace("iValue29;", "iValue29 * 2;").replace("unsafe { callPolicy", "unsafe { print(callPolicy")
        put(path, valid.replace("sumInputs);", "sumInputs));"))
        run(compiler, "check", cwd=app)
        run(compiler, "build", cwd=app)
        result["max_slots"] = run(compiler, "run", cwd=app)
        require(result["max_slots"] == "463", result)
    print("PASS check, build, LSP, previous output", result, flush=True)
    return result


HERE = TESTS / "interop/replies/reply18"


def contracts():
    from tests.interop.replies.native_ordered_reply_tests import decisions
    old = decisions()
    snapshots = old["sample"]["reply"]["snapshots"]
    text = old["label"]["reply"]["text"]

    def case(provider, inputs, answer="int64", **fields):
        return dict(reply=dict(provider=provider, result="int64", inputs=inputs, output=answer,
                               lifetime="call", thread="caller", reentrant=False, stop=1,
                               cleanup="before-return", **fields))
    return dict(
        output=case(["int64"], ["int64"], "copy List<int64>", snapshots=dict(snapshots, direction="output")),
        pairs=case([], ["int64"], "copy Map<int64, int64>", snapshots=dict(snapshots, direction="output")),
        unique=case([], ["int64"], "copy Set<int64>", snapshots=dict(snapshots, direction="output")),
        selectPerson=case(["weak Person"], ["weak Person"], "copy List<weak Person>",
                          snapshots=dict(snapshots, direction="output"), handles=old["consult"]["reply"]["handles"]),
        adjust=case(["weak Person", "int64"], ["weak Person", "int64"], handles=old["consult"]["reply"]["handles"]),
        people=case(["weak List<weak Person>", "int64"], ["copy List<weak Person>"],
                    snapshots=snapshots, handles=old["consult"]["reply"]["handles"]),
        children=case(["weak List<embed Person>", "int64"], ["copy List<weak Person>"],
                      snapshots=snapshots, handles=old["consult"]["reply"]["handles"]),
        rectangles=case([], ["copy List<struct Rect>"], snapshots=snapshots),
        chunks=case(["int64"], ["copy string"], "copy string", text=dict(text, limit=8),
                    limits=dict(bytes=8, entries=1)),
        rotate=case(["int64"]*5, ["int64"]*5),
        draw=case([], ["struct Tile"], "struct Tile"),
        samples=case([], ["copy List<int8>",
                          "copy List<int16>",
                          "copy List<int32>",
                          "copy List<int64>",
                          "copy List<uint8>",
                          "copy List<uint16>",
                          "copy List<uint32>",
                          "copy List<uint64>",
                          "copy List<bool>",
                          "copy List<float32>",
                          "copy List<float64>",
                          "copy List<char4>"], snapshots=snapshots),
        rows=case(["int64"], ["copy List<embed List<int64>>"], snapshots=snapshots),
        points=case([], ["copy List<struct Point>"], snapshots=snapshots),
        lines=case(["int64"], ["copy List<string>"], snapshots=snapshots, text=text),
        large=case(["int64"], ["copy string"], "copy string", text=dict(text, limit=2097154),
                   limits=dict(bytes=2097154, entries=1024)),
        table=case(["int64"], ["copy List<uint8>", "copy Map<int64, bool>", "copy Set<uint32>"],
                   snapshots=dict(snapshots, limit=1025), limits=dict(bytes=2048, entries=1025)))


def stack_usage(compiler, root):
    """Use Clang's frame data for this exact target. Do not sum unrelated callers."""
    import os
    import re
    flags = []
    env = dict(os.environ)
    clang = Path("/usr/bin/clang")
    if os.name == "nt":
        from tests.support.test_support import windows_clang_environment
        clang = compiler.parent / "llvm/bin/clang.exe"
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={compiler.parent / 'mingw'}"]
        env = windows_clang_environment(clang)
    result = {}
    for mode in ("O0", "O2"):
        run(clang, *flags, "-std=c99", "-" + mode, "-fstack-usage", "-I", HERE, "-c",
            root / "program.c", "-o", root / (mode + ".o"), cwd=root, env=env)
        frames = {}
        for line in (root / (mode + ".su")).read_text().splitlines():
            name, size, kind = line.rsplit("\t", 2)
            name = name.rsplit(":", 1)[-1]
            if re.search(r"meo_reply_(enter|dispatch|invoke|record)|_paint$", name):
                frames[name] = int(size)
        require(frames and max(frames.values()) < 131072, frames)
        result[mode] = frames
    return result


def positive(compiler, root, sanitize):
    from tests.interop.providers.native_call_plan_tests import sweep_program, compile_probe
    from types import SimpleNamespace
    import shutil
    probe = SimpleNamespace(compiler=compiler, root=root)
    exe, env = compile_probe(probe, "reference", HERE / "reference.c", HERE, sanitize)
    require(run(exe, cwd=root, env=env) == "42", "independent C reference")
    source = (HERE / "main.meo").read_text()
    run(compiler, "create", "cli", "advanced", cwd=root)
    app = root / "advanced"
    path = app / "src/advanced/main.meo"
    with (app / "meo.toml").open("a") as f:
        f.write('\n[native]\nsource="bridge.h"\nheaders=["provider.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* separate C unit */\n")
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, app / name)
    put(path, source)
    run(compiler, "check", cwd=app)
    start = time.monotonic()
    build = invoke(compiler, app, "build")
    require(build.returncode == 0, build.stderr)
    data = dict(build_ms=round((time.monotonic()-start)*1000, 2))
    require(run(compiler, "run", cwd=app) == "42", "handwritten reply failed")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("advanced" + compiler.suffix), cwd=app) == "42", "debug")
    print("PASS handwritten advanced callbacks in release and debug", flush=True)
    cases = [
        ("copy List<embed List<int64>>", "copy List<embed List<embed List<int64>>>", "one level"),
        ("copy List<int64>> cb", "copy List<uint8>> cb", "matching weak output"),
        ("this?.numberValue =", "yield(); this?.numberValue =", "forbids waits"),
        ("return original;", "yield(); return original;", "forbids waits"),
        ("2097154, 1024", "0, 1024", "positive integer"),
        ("2097154, 1024", "16777217, 1024", "positive integer"),
        ("2048, 1025", "2048, 65537", "positive integer"),
        ("copy List<Bound_Point>", ", ".join(["copy List<Bound_Point>"]*16), "32 expanded"),
        ("uint8[8192]", "uint8[8193]", "ineligible record field"),
        ("copy List<uint8>", "copy List<uint8?>", "nullable value types were removed"),
    ]
    data["errors"] = [rejected(compiler, app, path, source.replace(src, dest, 1), message)
                      for src, dest, message in cases]
    put(path, source)
    put(root / "test.meo", source.split("\n", 1)[1])
    out = root / "program.c"
    start = time.monotonic()
    run(compiler, "--emit-c", "--c-header", HERE / "provider.h", root / "test.meo", out, cwd=root)
    data.update(emit_ms=round((time.monotonic()-start)*1000, 2), bytes=out.stat().st_size)
    data["stack"] = stack_usage(compiler, root)
    link_start = time.monotonic()
    binary, profile_env = compile_probe(probe, "profile", HERE / "account.c", HERE, False, "-O2",
                              "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
                              "-DISOLATE_PROBE", "-DMEO_WORKERS=1")
    data.update(compile_link_ms=round((time.monotonic()-link_start)*1000, 2), executable_bytes=binary.stat().st_size)
    import re
    import subprocess
    def measure(exe, env):
        result = subprocess.run([exe, "count"], env=env, cwd=root, text=True, capture_output=True, timeout=25)
        require(result.returncode == 0 and result.stdout.strip() == "42" and "final 0" in result.stderr, result)
        return {k: int(v) for k, v in re.findall(r"(\w+) (\d+)", result.stderr)}
    data["timing"] = measure(binary, profile_env)
    require(data["timing"]["callbacks"] == 43 and
            0 < data["timing"]["callback_ns"] <= data["timing"]["provider_ns"], data["timing"])
    data["counts"] = sweep_program(probe, HERE, sanitize, HERE, "42", "-DREPLY_LEDGER",
                                   "-finstrument-functions")
    counts = data["counts"]
    require(counts["persons"] == 11 and counts["revoked_slots"] == 10 and
            counts["fields"] == counts["drops"] == 3 and counts["weak_release_calls"] >= counts["controls"] and
            all(counts[k] for k in ("controls", "keys", "descriptors", "outputs", "text", "storage")), counts)
    # ASan may move stack locals. Measure a separate run with the same
    # target and frame instrumentation, without sanitizer red zones.
    if sanitize:
        sample, env = compile_probe(probe, "frames", HERE / "account.c", HERE, False,
                                    "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                                    "-DISOLATE_PROBE", "-DMEO_WORKERS=1", "-DREPLY_LEDGER",
                                    "-finstrument-functions")
        data["stack_span"] = measure(sample, env)["stack_span"]
    else:
        data["stack_span"] = counts["stack_span"]
    require(data["stack_span"] > 8192, data["stack_span"])
    missing = subprocess.run([root / ("account" + compiler.suffix), "omit-drop"], cwd=root, text=True,
                             capture_output=True, timeout=25)
    require(missing.returncode == 98 and "missing field destruction" in missing.stderr and
            "Sanitizer" not in missing.stderr, missing)
    bad = subprocess.run([root / ("account" + compiler.suffix), "unicode"], cwd=root, text=True,
                         capture_output=True, timeout=25)
    require(bad.returncode == 1 and "invalid Unicode scalar" in bad.stderr and "pending 0" in bad.stderr
            and "final 0" in bad.stderr and "Sanitizer" not in bad.stderr, bad)
    data.update(sanitized=sanitize, leak_detection=sanitize and sys.platform == "linux")
    print("PASS cleanup, both denial modes", data["counts"], flush=True)
    code = "module advanced;\n" + source[source.index("class Person"):source.index("void main()")]
    p = Project(compiler, root / "author", "advanced", "provider.h", "provider.c",
                code.replace("int64 verify()", "public int64 verify()"))
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, p.pkg / name)
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('headers=["bindings.h"]', 'headers=["provider.h","bindings.h"]'))
    put(p.pkg / "VERSION", "1\n")
    functions = contracts()
    report = p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    approved = json.loads(p.approved.read_bytes())
    files, expected = render("advanced", "provider.h", report, approved["contracts"])
    require(expected == rows and all((image / path).read_bytes() == value for path, value in files.items()),
            "generated package mismatch")
    client, lines = p.consumer(image)
    require(lines == ["42"], lines)
    before = tree(p.out), p.approved.read_bytes(), published(client)
    for key, value, error in (("bytes", 16777217, "copy limits"), ("entries", 0, "copy limits"),
                              ("entries", 1026, "snapshot contract")):
        bad = contracts()
        bad["table"]["reply"]["limits"][key] = value
        p.review(bad, error=error)
        require(before == (tree(p.out), p.approved.read_bytes(), published(client)), "review rollback")
    data.update(bindings=len(rows), generated_c_bytes=sum(len(b) for path, b in files.items()
                if str(path).endswith((".c", ".h"))), provider_c_bytes=(HERE / "provider.c").stat().st_size)
    print("PASS review, independent installed consumer and rollback", flush=True)
    return data


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="advanced replies ") as folder:
        root = Path(folder).resolve()
        result = boundary(compiler, root, args.baseline)
        if not args.baseline:
            result.update(positive(compiler, root, args.sanitize))
        if args.report:
            put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")
