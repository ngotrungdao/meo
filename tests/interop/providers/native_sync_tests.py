"""Handwritten and generated synchronous scalar replies, diagnostics and cleanup."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile

from tests.interop.bindings.native_author_tests import VALUE, binding, require
from tests.interop.bindings.native_generation_tests import Project, ROOT, SQLITE_SHA3, published, put, run, tree
from tests.interop.providers.native_types_tests import invoke, lsp_rejection
from tests.support.test_support import build_windows_executable

HERE = ROOT / "tests/interop/replies/sync166"


def setup(root, archive):
    require(hashlib.sha3_256(archive.read_bytes()).hexdigest() == SQLITE_SHA3, "SQLite pin")
    with zipfile.ZipFile(archive) as z:
        for name in ("sqlite3.c", "sqlite3.h"):
            (root / name).write_bytes(z.read("sqlite-amalgamation-3550000/" + name))
    for name in ("provider.c", "provider.h"):
        shutil.copyfile(HERE / name, root / name)


def package_provider(compiler, root, package):
    for name in ("provider.h", "provider.c", "sqlite3.c", "sqlite3.h"):
        shutil.copyfile(root / name, package / name)
    if os.name != "nt":
        # Like sqlite_project, let the pinned amalgamation set feature macros
        # before the first libc header. Keep the ordinary package link plan.
        archive = root / "provider.a"
        if not archive.exists():
            clang = compiler.parent / "llvm/bin/clang"
            run(clang, "-std=c99", "-c", "provider.c", "sqlite3.c", cwd=root)
            run("/usr/bin/ar", "rcs", archive, "provider.o", "sqlite3.o", cwd=root)
        shutil.copyfile(archive, package / "provider.a")
        manifest = package / "meo.toml"
        text = manifest.read_text().replace('units=["provider.c","sqlite3.c"]\n', '')
        put(manifest, text.replace(',"provider.c","sqlite3.c"', '') +
            'libraries=["provider.a"]\nlinked_symbols=["query","trace","settled"]\n')


def build_probe(compiler, root, name, flags, sanitize):
    exe = root / (name + compiler.suffix)
    includes = [root, HERE.parent]
    units = [HERE / (name + ".c"), root / "sqlite3.c"]
    flags += ["-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
              "-DMEO_WORKERS=1", "-DISOLATE_PROBE"]
    env = dict(os.environ)
    if os.name == "nt":
        build_windows_executable(compiler, exe, units, root, includes, flags)
    else:
        if sanitize:
            flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-fno-omit-frame-pointer"]
            env["ASAN_OPTIONS"] = "detect_leaks=1" if sys.platform == "linux" else "detect_leaks=0"
        run("/usr/bin/clang", "-std=c99", *flags, *(x for d in includes for x in ("-I", d)),
            *units, "-o", exe, "-pthread", "-lm", "-ldl", cwd=root)
    return exe, env


def direct(compiler, root):
    run(compiler, "create", "cli", "direct", cwd=root)
    app = root / "direct"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["provider.h"]\nunits=["provider.c","sqlite3.c"]\n')
    put(app / "bridge.h", "/* Separate provider. */\n")
    package_provider(compiler, root, app)
    path = app / "src/direct/main.meo"
    source = (HERE / "direct.meo").read_text()
    put(path, source)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    expected = run(compiler, "run", cwd=app)
    require(expected == "42", expected)
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("direct" + compiler.suffix), cwd=app) == expected, "debug")
    print("PASS handwritten SQLite replies, seed failure, throw, recovery and debug", flush=True)
    saved = published(app)
    h = app / "provider.h"
    header = h.read_text()
    for change in ("uint32_t ticket", "int64_t ticket"):
        put(h, header.replace("uint64_t ticket", change))
        r = invoke(compiler, app, "build")
        require(r.returncode and "conflicting types" in r.stderr and "query" in r.stderr and
                "main.meo:3:" in r.stderr and saved == published(app), r)
    put(h, header)
    cases = [
        ("int64 seedValue, c_reply_int64 policyValue", "c_reply_int64 policyValue", "requires an ordinary extern"),
        ("int64 seedValue,", "c_in int64 seedValue,", "requires an ordinary extern"),
        ("int64 query(", "c_int query(", "requires an ordinary extern"),
        ("policyValue);", "policyValue, int64 more);", "requires an ordinary extern"),
        ("query(seed(), policy)", "query(seed(), 42)", "requires a named"),
        ("query(seed(), policy)", "query(seed(), seed)", "requires a named"),
        ("query(seed(), policy)", "query(seed(), settled)", "requires a named"),
        ("query(seed(), policy)", "query(seed(), (int64 yValue) { return yValue; })", "requires a named"),
        ("int64 twice(int64 xValue) { return xValue * 2; }",
         "int64 twice(int64 xValue) { return policy(xValue); }", "forbids recursive"),
        ("return xValue * 2;", "yield(); return xValue;", "forbids waits"),
        ("return twice(xValue) + 1;", "yield(); return xValue;", "forbids waits"),
        ("return xValue * 2;", "unsafe { return trace(); }", "forbids unsafe"),
        ("return xValue * 2;", "while (xValue == 1) { return 0; } return xValue;", "forbids waits"),
        ("return xValue * 2;", "own Task<void> pending = async { yield(); }; await pending; return xValue;",
         "c_reply"),
        ("int64 twice(int64 xValue) { return xValue * 2; }",
         "class Shared { static int64 countValue = 1; } int64 twice(int64 xValue) { return Shared.countValue; }",
         "only scalar expressions"),
        ("int64 twice(int64 xValue) { return xValue * 2; }",
         "alias Action = int64 Function(int64); int64 twice(int64 xValue) { Action fnValue = decrease; return fnValue(xValue) ?? 0; }",
         "c_reply"),
        ("query(seed(), policy)", "int64 localValue = 2; query(seed(), (int64 yValue) { return localValue; })",
         "requires a named"),
        ("query(seed(), policy)", "query(true, policy)", "expected"),
        ("void main() { print(verify()); }", "void main() { query(2, policy); }", "requires an unsafe"),
        ("void main() { print(verify()); }",
         "void main() { try { seed(); } finally { unsafe { query(2, policy); } } }", "not allowed in finally"),
        ("void main() { print(verify()); }",
         "void main() { try { seed(); } finally { verify(); } }", "not allowed in finally"),
        ("void main() { print(verify()); }",
         "alias Action = int64 Function(); void main() { Action f = verify; try { seed(); } finally { f(); } }",
         "not allowed in finally"),
        ("void main() { print(verify()); }",
         "void main() { unsafe { query(2); } }", "too few arguments"),
        ("void main() { print(verify()); }",
         "void main() { unsafe { query(); } }", "too few arguments"),
        ("void main() { print(verify()); }",
         "void main() { unsafe { query(2, policy, 0); } }", "too many arguments"),
        ("void main() { print(verify()); }",
         "alias Fn = int64 Function(int64); void main() { unsafe { Fn fnValue = policy; query(2, fnValue); } }",
         "requires a named"),
        ("void main() { print(verify()); }",
         "bool bad(int64 xValue) { return false; } void main() { unsafe { query(2, bad); } }", "requires a named"),
        ("void main() { print(verify()); }",
         "alias Fn = int64 Function(int64, int64); void main() { Fn fnValue = query; }", "cannot be used as a callable"),
        ("query(seed(), policy)", "int64 p = 0; query(seed(), p)", "requires a named"),
        ("int64 twice(int64 xValue) { return xValue * 2; }",
         "int64 twice(int64 xValue) { return twice(xValue); }", "forbids recursive"),
    ]
    for old, new, message in cases:
        candidate = source.replace(old, new)
        line = next(i for i, text in enumerate(candidate.splitlines(), 1) if new in text)
        put(path, candidate)
        first = None
        for cmd in ("check", "build"):
            r = invoke(compiler, app, cmd)
            require(r.returncode and f"main.meo:{line}:" in r.stderr and message in r.stderr and
                    saved == published(app), (new, line, r))
            diagnostic = r.stderr.splitlines()[0]
            if first is not None:
                require(first == diagnostic, (first, diagnostic))
            first = diagnostic
        lsp_rejection(compiler, app, path, message, line)
    put(path, source)
    require(run(compiler, "run", cwd=app) == expected, "repaired handwritten replies")
    print("PASS reply signatures, effects, LSP, header validation and rollback", flush=True)
    return expected


def generated(compiler, root, expected):
    # Reuse the identical policy and trace assertions. Only the externs change.
    source = (HERE / "direct.meo").read_text()
    body = source[source.index("exception Stop"):source.index("void main()")]
    p = Project(compiler, root / "author", "sample", "provider.h", "provider.c", "module sample;\n" + body)
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text().replace('"provider.c"]', '"provider.c","sqlite3.c"]'))
    package_provider(compiler, root, p.pkg)
    put(p.pkg / "VERSION", "1\n")
    spec = dict(lifetime="call", thread="caller", reentrant=False, stop=1, cleanup="before-return")
    functions = dict(query=dict(reply=spec), trace=binding(VALUE), settled=binding(VALUE))
    p.inspect(functions)
    p.review(functions)
    image, rows = p.generate()
    require(rows["query"]["outcome"] == "direct binding" and rows["query"]["reply"] == spec, rows)
    require(source.splitlines()[2] in (image / "src/sample/bindings.meo").read_text(), rows)
    app, output = p.consumer(image)
    require(output == [expected], output)
    saved = tree(p.out), published(app)
    for key, value, error in (("thread", "foreign", "caller-thread"), ("reentrant", True, "caller-thread"),
                              ("cleanup", "later", "before return"), ("lifetime", "registered", "caller-thread"),
                              ("stop", 0, "integer stop"), ("stop", True, "integer stop")):
        p.review(dict(functions, query=dict(reply=dict(spec, **{key: value}))), error=error)
    p.review(dict(functions, query=dict(reply={})), error="missing fields")
    p.review(functions)
    h = p.pkg / "provider.h"
    original = h.read_text()
    for i, (old, new) in enumerate((("int64_t *", "const int64_t *"), ("int (*Reply)", "void (*Reply)"),
                                    ("int64_t *)", "int64_t *, ...)"), ("uint64_t ticket", "int64_t ticket"))):
        put(h, original.replace(old, new))
        if not i:
            p.generate(error="changed")
        p.inspect(functions)
        p.review(functions, error="reply requires")
    require(saved == (tree(p.out), published(app)), "reply rejection changed publication")
    print("PASS generated package, handwritten trace, rejected ABI and contract drift", flush=True)
    return output[0]


def accounting(compiler, root, sanitize):
    program = (HERE / "direct.meo").read_text().split("\n", 1)[1]
    put(root / "direct.meo", program)
    run(compiler, "--emit-c", "--c-header", root / "provider.h", root / "direct.meo",
        root / "program.c", cwd=root)
    c = (root / "program.c").read_text()
    require("meo_reply_invoke(" in c and "#define MEO_TASKS " not in c, "task-free lowering")
    exe, env = build_probe(compiler, root, "account", [], sanitize)
    r = subprocess.run([exe, "count"], cwd=root, env=env, text=True, capture_output=True, timeout=20)
    require(r.returncode == 0 and r.stdout.strip() == "42" and "final 0" in r.stderr and
            "db=3 stmt=3 drops=3 calls=8 stops=1 sqlite_live=0" in r.stderr and "Sanitizer" not in r.stderr, r)
    sites = int(re.search(r"allocation attempts (\d+)", r.stderr)[1])
    require(sites > 0, r)
    for index in range(1, sites + 1):
        for how in ("once", "repeat"):
            bad = subprocess.run([exe, str(index), how], cwd=root, env=env,
                                 text=True, capture_output=True, timeout=20)
            require(bad.returncode == 1 and "final 0" in bad.stderr and
                    "sqlite_live=0" in bad.stderr and "Sanitizer" not in bad.stderr and
                    ("failed" in bad.stderr or "OutOfMemoryException" in bad.stderr), bad)
    print("PASS task-free reply allocation failures", sites, "per mode", flush=True)
    return dict(peak=int(re.search(r"peak (\d+) final 0", r.stderr)[1]), final=0,
                sites_per_mode=sites, db=3, stmt=3, drops=3, calls=8, stops=1, sqlite_live=0)


def suspension(compiler, root):
    # Existing scoped-borrow effects supply an independent negative control.
    # No candidate with a wait may reach the provider, even through a helper.
    run(compiler, "create", "cli", "effects", cwd=root)
    app = root / "effects"
    main = app / "src/effects/main.meo"
    source = """module effects;
import std.console { print };
alias Action = void Function();
void pause() { yield(); }
void mark() { print(42); }
void guarded(weak NativeBuffer bytesView) { Action fnValue = mark; fnValue(); }
void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(1);
    weak NativeBuffer ref_bytes = bytesOwner;
    guarded(ref_bytes);
}
"""
    put(main, source)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "non-suspending indirect control")
    saved = published(app)
    for body in ("yield();", "pause();", "Action fnValue = pause; fnValue();"):
        put(main, source.replace("Action fnValue = mark; fnValue();", body))
        message = "buffer borrow in 'guarded' may suspend"
        for command in ("check", "build"):
            r = invoke(compiler, app, command)
            require(r.returncode and message in r.stderr and "main.meo:6:" in r.stderr and
                    published(app) == saved, (body, r))
        lsp_rejection(compiler, app, main, message, 6)
    put(main, source)
    require(run(compiler, "run", cwd=app) == "42", "repaired project")
    print("PASS direct, helper and callable suspension controls", flush=True)


def feasibility(compiler, root, sanitize):
    run(compiler, "--emit-c", "--c-header", root / "provider.h", HERE / "probe.meo",
        root / "program.c", cwd=root)
    symbols = set(re.findall(r"\bmeo_f_\w*706f6c696379_1\b", (root / "program.c").read_text()))
    require(len(symbols) == 1, symbols)
    exe, env = build_probe(compiler, root, "probe", ["-DTEST_POLICY=" + symbols.pop()], sanitize)
    results = {}
    for mode, label in enumerate(("normal", "fatal", "oom", "indirect_wait", "indirect_await")):
        r = subprocess.run([exe, str(mode), "count"], cwd=root, env=env, text=True, capture_output=True, timeout=20)
        print(label, r.returncode, r.stdout.strip(), r.stderr[:600], flush=True)
        require(r.returncode == int(mode != 0) and "final 0" in r.stderr and
                "sqlite_live=0" in r.stderr and "Sanitizer" not in r.stderr, r)
        facts = {k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", r.stderr)}
        require(facts["guards"] == (0 if mode == 4 else 7) and
                facts["rejected"] == (0 if mode == 4 else 6) and
                facts["db"] == facts["stmt"] == facts["drops"] == (5, 3, 3, 3, 1)[mode]
                and facts["suppressed"] == facts["stops"] == (1 if mode else 2), facts)
        if not mode:
            require(r.stdout.strip() == "42" and facts["cancel"] == 1, r)
        else:
            errors = {1: "integer arithmetic error", 2: "exception storage failed",
                      3: "operation prohibited in atomic block", 4: "operation prohibited in atomic block"}
            require(errors[mode] in r.stderr, r)
        require(facts["calls"] == (12, 7, 8, 7, 1)[mode], facts)
        facts["peak"] = int(re.search(r"peak (\d+) final 0", r.stderr)[1])
        facts["final"] = 0
        if not mode:
            sites = int(re.search(r"allocation attempts (\d+)", r.stderr)[1])
            require(sites > 0, r)
            for index in range(1, sites + 1):
                for how in ("once", "repeat"):
                    bad = subprocess.run([exe, "0", str(index), how], cwd=root, env=env,
                                         text=True, capture_output=True, timeout=20)
                    require(bad.returncode == 1 and "final 0" in bad.stderr and
                            "sqlite_live=0" in bad.stderr and "Sanitizer" not in bad.stderr and
                            ("failed" in bad.stderr or "OutOfMemoryException" in bad.stderr), bad)
            facts["sites_per_mode"] = sites
            print("PASS checked allocation failures", sites, "per mode", flush=True)
        results[label] = facts
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sqlite", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="native replies ") as directory:
        root = Path(directory).resolve()
        setup(root, args.sqlite)
        trace = direct(compiler, root)
        generated_trace = generated(compiler, root, trace)
        account = accounting(compiler, root, args.sanitize)
        suspension(compiler, root)
        data = dict(direct=trace, generated=generated_trace, accounting=account,
                    probe=feasibility(compiler, root, args.sanitize), sanitized=args.sanitize,
                    leak_detection=args.sanitize and sys.platform == "linux")
        if args.report:
            put(args.report, json.dumps(data, sort_keys=True, indent=2) + "\n")
