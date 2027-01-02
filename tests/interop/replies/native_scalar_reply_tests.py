"""Checked scalar C replies in ordinary projects, generated packages and fault probes."""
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

from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_generation_tests import Project, ROOT, published, put, run, tree
from tests.interop.providers.native_types_tests import invoke, lsp_rejection
from tests.support.test_support import build_windows_executable

HERE = ROOT / "tests/interop/replies/scalar166a"


def handwritten(compiler, root):
    run(compiler, "create", "cli", "checks", cwd=root)
    app = root / "checks"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["scalar.h"]\nunits=["provider.c"]\n')
    put(app / "bridge.h", "/* Provider compiled separately. */\n")
    for name in ("scalar.h", "provider.c"):
        shutil.copyfile(HERE / name, app / name)
    path = app / "src/checks/main.meo"
    program = (HERE / "main.meo").read_text()
    put(path, program)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "handwritten replies")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("checks" + compiler.suffix), cwd=app) == "42", "debug")
    print("PASS handwritten scalar replies, throw, signed zero, infinity, NaN, stale and wrong shape", flush=True)
    saved = published(app)
    cases = [
        ("c_reply<int64, bool>", "c_reply<string, bool>", "c_reply requires fixed-width"),
        ("c_reply<int64, bool>", "c_reply<int64, NativePtr>", "c_reply requires fixed-width"),
        ("c_reply<int64, bool>", "c_reply<int64, c_int>", "c_reply requires fixed-width"),
        ("c_reply<int64, bool>", "c_reply<int64?, bool>", "cannot be nullable"),
        ("c_reply<int64, bool>", "c_reply<int64, bool?>", "cannot be nullable"),
        ("c_reply<int64, bool>", "c_reply<int64>", "expected ','"),
        ("c_reply<int64, bool>", "c_reply<int64, bool, bool>", "expected '>'"),
        ("c_reply<int64, bool>", "c_reply<int32, bool>", "requires an ordinary extern"),
        ("c_reply<int64, bool>", "c_reply<int64, int64>", "requires an ordinary extern"),
        ("bool accept(int64", "bool accept(c_in int64", "requires an ordinary extern"),
        ("bool accept(int64", "atomic_safe bool accept(int64", "requires an ordinary extern"),
        ("void main() {", "bool named({int64 xValue}) { return true; } void main() { unsafe { accept(1, named); }",
         "named top-level bool(int64)"),
        ("accept(0, positive)", "accept(0, word)", "named top-level bool(int64)"),
        ("letter('a', echo)", "letter('a', word)", "named top-level char4(char4)"),
        ("bits(1114112, word)", "bits(1114112, echo)", "named top-level uint32(uint32)"),
        ("accept(0, positive)", "accept(0, (int64 xValue) { return true; })", "requires a named"),
        ("return xValue > 0;", "yield(); return xValue > 0;", "forbids waits"),
        ("return xValue > 0;", "return positive(xValue);", "forbids recursive"),
        ("return xValue > 0;", "unsafe { return settled() == 1; }", "c_reply forbids"),
        ("return xValue > 0;", 'string nameValue = "no"; return true;', "non-null scalar locals"),
        ("letter('a', echo)", "letter('a')", "too few arguments"),
    ]
    for old, new, message in cases:
        candidate = program.replace(old, new)
        line = next(i for i, s in enumerate(candidate.splitlines(), 1) if new in s)
        put(path, candidate)
        errors = []
        for cmd in ("check", "build"):
            r = invoke(compiler, app, cmd)
            require(r.returncode and f"main.meo:{line}:" in r.stderr and message in r.stderr
                    and saved == published(app), (new, line, r))
            errors.append(r.stderr.splitlines()[0])
        require(errors[0] == errors[1], errors)
        lsp_rejection(compiler, app, path, message, line)
    put(path, program)
    header = app / "scalar.h"
    original = header.read_text()
    for old, new in (("_Bool *", "uint8_t *"), ("uint64_t, double,", "uint64_t, float,")):
        put(header, original.replace(old, new))
        r = invoke(compiler, app, "build")
        require(r.returncode and "conflicting types" in r.stderr and "main.meo:" in r.stderr
                and published(app) == saved, r)
    put(header, original)
    require(run(compiler, "run", cwd=app) == "42", "repaired project")
    task = program.replace("void main()", "void exercise()") + """
void main() {
    own Task<void> childOwner = async { exercise(); };
    await childOwner;
}
"""
    put(path, task)
    require(run(compiler, "run", cwd=app) == "42", "mixed scalar replies from task")
    print("PASS scalar reply diagnostics", len(cases), "check/build/LSP cases and two ABI changes", flush=True)
    return len(cases)


def account(compiler, root, sanitize):
    put(root / "account.meo", (HERE / "main.meo").read_text().split("\n", 1)[1])
    run(compiler, "--emit-c", "--c-header", HERE / "scalar.h", root / "account.meo",
        root / "program.c", cwd=root)
    c = (root / "program.c").read_text()
    instances = re.findall(r"^MEO_DEFINE_REPLY\(([^,]*),", c, re.M)
    require(sorted(instances) == ["_char4_char4", "_float64_float64", "_int64_bool", "_uint32_uint32"],
            instances)
    exe = root / ("account" + compiler.suffix)
    includes = [root, HERE.parent, HERE]
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS"]
    env = dict(os.environ)
    if os.name == "nt":
        build_windows_executable(compiler, exe, [HERE / "account.c"], root, includes, flags)
    else:
        if sanitize:
            flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
            env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
        run("/usr/bin/clang", "-std=c99", *flags, *(x for d in includes for x in ("-I", d)),
            HERE / "account.c", "-o", exe, "-pthread", "-lm", cwd=root)

    def execute(*args, failure=False):
        r = subprocess.run([exe, *args], cwd=root, env=env, text=True, capture_output=True, timeout=15)
        counters = re.search(r"opened=(\d+) released=(\d+) stops=(\d+)", r.stderr)
        require(r.returncode == int(failure) and "final 0" in r.stderr and "Sanitizer" not in r.stderr
                and counters and counters[1] == counters[2], r)
        return r, int(counters[1]), int(counters[3])

    result, opened, stops = execute("0", "count")
    require(result.stdout.strip() == "42" and opened == 7 and stops == 1, result)
    for mode in "SHRT":
        bad, calls, stopped = execute(mode, "count", failure=True)
        require("invalid Unicode scalar from native function" in bad.stderr and not bad.stdout
                and calls == 6 and stopped == (2 if mode in "SH" else 1), bad)
    sites = int(re.search(r"allocation attempts (\d+)", result.stderr)[1])
    require(sites > 0, result)
    for index in range(1, sites + 1):
        for how in ("once", "repeat"):
            bad, _, _ = execute("0", str(index), how, failure=True)
            require("failed" in bad.stderr or "OutOfMemoryException" in bad.stderr, bad)
    print("PASS checked Unicode input and result, zero live bytes,", sites, "allocation failures per mode",
          flush=True)
    return dict(final=0, peak=int(re.search(r"peak (\d+) final 0", result.stderr)[1]),
                sites_per_mode=sites, unicode_faults=4, acquisitions=opened, releases=opened)


# The independent C fixture checks the actual rank, spelling and value for
# every position. uint32_t appears twice, once with Unicode semantics.
TYPES = {
    "int8": ("int8_t", "-128", "-128"),
    "int16": ("int16_t", "-32768", "-32768"),
    "int32": ("int32_t", "-2147483648", "INT32_MIN"),
    "int64": ("int64_t", "-9223372036854775808", "INT64_MIN"),
    "uint8": ("uint8_t", "255", "UINT8_MAX"),
    "uint16": ("uint16_t", "65535", "UINT16_MAX"),
    "uint32": ("uint32_t", "4294967295", "UINT32_MAX"),
    "uint64": ("uint64_t", "18446744073709551615", "UINT64_MAX"),
    "float32": ("float", "1.25", "1.25f"),
    "float64": ("double", "-3.125", "-3.125"),
    "bool": ("_Bool", "false", "0"),
    "char4": ("uint32_t", "'" + chr(0x10ffff) + "'", "0x10ffff"),
}


def matrix(compiler, root):
    spec = dict(lifetime="call", thread="caller", reentrant=False, stop=1, cleanup="before-return")
    functions = {}
    header, unit = ["#include <stdint.h>"], ['#include "matrix.h"', "#include <stdlib.h>"]
    api = ["module pairs;", "exception WrongInput {}"]
    tests = ["public int64 verify() {", "    unsafe {"]
    declarations = []
    for source, (ci, seed, raw_seed) in TYPES.items():
        for dest, (co, answer, raw_answer) in TYPES.items():
            index = len(functions)
            symbol, handler = f"ask{index}", f"choose{index}"
            functions[symbol] = dict(reply=dict(spec, input=source, output=dest))
            proto = f"{co} {symbol}({ci} seed, int (*reply)(uint64_t, {ci}, {co} *), uint64_t id)"
            header.append(proto + ";")
            unit.extend([proto + " {", f"    {co} result;",
                         f"    if (seed != {raw_seed} || reply(id, seed, &result) || result != {raw_answer}) abort();",
                         "    return result;", "}"])
            declarations.append(f'extern "C" {dest} {symbol}({source} seedValue, c_reply<{source}, {dest}> policyValue);')
            api.extend([f"{dest} {handler}({source} inputValue) {{",
                        f"    if (inputValue != {seed}) {{ throw WrongInput(); }}",
                        f"    return {answer};", "}"])
            tests.extend([f"        {dest} resultValue{index} = {symbol}({seed}, {handler});",
                          f"        if (resultValue{index} != {answer}) {{ return -{index+1}; }}"])
    tests.extend(["    }", "    return 42;", "}"])
    p = Project(compiler, root, "pairs", "matrix.h", "matrix.c", "\n".join(api + tests) + "\n")
    put(p.pkg / "matrix.h", "\n".join(header) + "\n")
    put(p.pkg / "matrix.c", "\n".join(unit) + "\n")
    put(p.pkg / "VERSION", "1\n")
    p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    generated = (image / "src/pairs/bindings.meo").read_text().splitlines()
    require(len(rows) == len(TYPES)**2 and all(row["outcome"] == "direct binding" and
            row["reply"] == functions[name]["reply"] for name, row in rows.items()), "reviewed pairs")
    require(set(declarations).issubset(generated), set(declarations) - set(generated))
    app, output = p.consumer(image)
    require(output == ["42"], output)
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("consumer" + compiler.suffix), cwd=app) == "42", "debug matrix")
    before = tree(p.out), published(app)
    for bad, error in ((spec, "reply requires"), (dict(spec, input="int8"), "missing fields"),
                       (dict(spec, input="string", output="int8"), "non-null scalar"),
                       (dict(spec, input="int8", output="uint8"), "reply requires"),
                       (dict(spec, input="int32", output="int8"), "reply requires")):
        p.review(dict(functions, ask0=dict(reply=bad)), error=error)
    require(before == (tree(p.out), published(app)), "failed review changed package or consumer")
    print("PASS", len(rows), "reviewed input/output pairs in release and debug, failed review rollback", flush=True)
    return len(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="scalar replies ") as directory:
        root = Path(directory).resolve()
        diagnostics = handwritten(compiler, root)
        accounting = account(compiler, root, args.sanitize)
        pairs = matrix(compiler, root / "author")
        if args.report:
            data = dict(diagnostics=diagnostics, accounting=accounting, pairs=pairs,
                        sanitized=args.sanitize, leak_detection=args.sanitize and sys.platform == "linux")
            put(args.report, json.dumps(data, sort_keys=True, indent=2) + "\n")
