"""Installed Phase 20 projects plus per-allocation failure and cleanup tests."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import tempfile
import time
import sys
import unicodedata
from types import SimpleNamespace
import zipfile

from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.bindings.native_generation_tests import run, put
from tests.interop.bindings.native_author_tests import require

HERE = TESTS / "stdlib/packages/installed_packages"


def expected_zip():
    out = io.BytesIO()
    # The reference tool always sets the UTF-8 flag, including ASCII names.
    class Utf8Info(zipfile.ZipInfo):
        def _encodeFilenameFlags(self):
            return self.filename.encode(), self.flag_bits | 0x800

    with zipfile.ZipFile(out, "w") as archive:
        for name, data, mode in [("empty/", b"", 0x41ed0010), ("data.bin", b"123456789", 0x81a40000)]:
            item = Utf8Info(name)
            item.create_system = 3
            item.external_attr = mode
            archive.writestr(item, data)
    return out.getvalue()


def allocations(compiler, root, name, sanitize):
    raw = HERE / (name + ".meo")
    run(compiler, "--emit-c", raw, root / "program.c", cwd=root)
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "allocation-check",
        TESTS / "memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS",
        "-DMEO_TRACK_REALLOC", "-DPROCESS_ARGUMENT_PROBE")

    def invoke(*params):
        with tempfile.TemporaryDirectory(dir=root) as work:
            if name == "stream":
                shutil.copyfile(root / "probe/tool.path", Path(work) / "tool.path")
            p = subprocess.run([probe, *params], cwd=work, env=env, text=True, capture_output=True, timeout=20)
            require(re.search(r"peak \d+ final 0\s*$", p.stderr, re.M) and
                    "Sanitizer" not in p.stderr and "runtime error:" not in p.stderr and
                    "MEO child cleanup:" not in p.stderr, p)
            if name == "lifetime":
                require(not list(Path(work).iterdir()), p)
            return p

    good = invoke("count")
    require(good.returncode == 0 and good.stdout.strip(), good)
    n = int(re.search(r"allocation attempts (\d+)", good.stderr)[1])
    print(name, good.stderr.strip(), flush=True)
    require(n > 0, good)
    for i in range(1, n + 1):
        for mode in ("once", "repeat"):
            p = invoke(str(i), mode)
            # A failed allocation inside a negative test may be caught as a
            # package error. All positive assertions must still pass in that case.
            require((p.returncode == 1 and ("MEO " in p.stderr or "OutOfMemoryException" in p.stderr)
                     and "uncaught exception 'Failed'" not in p.stderr)
                    or (p.returncode == 0 and p.stdout == good.stdout), p)
    require(invoke().stdout == good.stdout, "retry")
    print("PASS", name, "both failure modes and retry", flush=True)


def profile(compiler, root, app, sanitize):
    tool = compiler.with_name("meo-bind" + compiler.suffix)
    run(tool, "generate-support", "probe.h", "--prefix", "Probe", "--slots", "2", cwd=app)
    clang = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    put(app / "test.h", "enum { ANSWER = 42 };")
    for mode, extra in [("whole", []), ("filter", ["-Xclang", "-ast-dump-filter=ANSWER"])]:
        put(app / mode, run(clang, "-x", "c", "-fsyntax-only", "-Xclang", "-ast-dump=json",
                            *extra, "test.h", cwd=app))
    run(compiler, "--emit-c", HERE / "profile.meo", root / "program.c", cwd=root)
    exe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "metrics",
        TESTS / "memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS", "-DMEO_AST_PROFILE")
    library = compiler.parent / "stdlib"
    names = sorted(f.relative_to(library).as_posix() for f in library.rglob("*") if f.is_file())
    require(len(names) > 20, names)
    put(app / "names", "\n".join(reversed(names)))
    def file_keys(value):
        if isinstance(value, list):
            return sum(map(file_keys, value))
        if isinstance(value, dict):
            return int("file" in value) + sum(map(file_keys, value.values()))
        return 0
    expected_files = file_keys(json.loads((app / "whole").read_bytes())["inner"])
    require(expected_files > 0, "missing AST file locations")
    for mode in ("append", "join", "concat", "read", "offset", "whole", "walk", "prune", "filter", "inventory"):
        put(app / "mode", mode)
        start = time.monotonic_ns()
        p = subprocess.run([exe, "count"], cwd=app, capture_output=True, env=env, timeout=30)
        elapsed = (time.monotonic_ns() - start) / 1e6
        expected = "42" if mode in ("whole", "filter") else "5530" if mode in ("read", "offset") else lines()
        if mode in ("walk", "prune"):
            expected = str(expected_files)
        if mode == "inventory":
            expected = "|".join(names)
            print("installed provider files", len(names))
        require(p.returncode == 0 and p.stdout.decode().strip() == expected and
                b"final 0" in p.stderr and b"Sanitizer" not in p.stderr, p)
        print(mode, round(elapsed, 2), p.stderr.decode().strip().replace("\n", " "), flush=True)


def lines():
    return "".join(f"public final int32 v_FLAG{i} = {i};" for i in range(32))


def inspection(compiler, app):
    pkg = app / "adder"
    (pkg / "src/adder").mkdir(parents=True)
    put(pkg / "meo.toml", '[package]\nname="adder"\nkind="library"\n[native]\nsource="add.h"\nunits=["add.c"]\n')
    put(pkg / "src/adder/main.meo", "module adder;\n")
    put(pkg / "test café.h", "#warning sample_marker\nLABEL\n")
    put(pkg / "add.h", "enum { ANSWER = 42 };\n")
    put(pkg / "add.c", '#include "add.h"\n')
    sha = hashlib.sha256((pkg / "add.h").read_bytes()).hexdigest()
    put(app / "request.toml", f'[input]\nheader="add.h"\nsymbol="ANSWER"\nvalue="42"\nsha256="{sha}"\n')
    put(app / "driver.path", str(compiler))
    tool = compiler.with_name("meo-bind" + compiler.suffix)
    run(tool, "--root", app, "inspect", "adder/add.h", "reference.json", "--constants", "ANSWER", cwd=app)
    run(tool, "--root", app, "verify-constants", "adder/add.h", "reference.json", "--finals", "expected.meo", cwd=app)


def consume(compiler, app):
    fragment = (app / "generated.meo").read_bytes()
    inventory = (app / "inventory.txt").read_bytes()
    twin = app.parent / "alternate"
    twin.mkdir()
    source = app / "adder"
    for path in sorted(source.rglob("*"), reverse=True):
        target = twin / "adder" / path.relative_to(source)
        if path.is_file():
            target.parent.mkdir(exist_ok=True, parents=True)
            target.write_bytes(path.read_bytes())
    for name in ("request.toml", "driver.path"):
        (twin / name).write_bytes((app / name).read_bytes())
    executable = app / "build" / ("probe" + compiler.suffix)
    require(run(executable, cwd=twin) == "42" and (twin / "inventory.txt").read_bytes() == inventory
            and (twin / "generated.meo").read_bytes() == fragment, "tree ordering")
    require(fragment == (app / "expected.meo").read_bytes(), fragment)
    run(compiler, "create", "cli", "consumer", cwd=app.parent)
    child = app.parent / "consumer"
    put(child / "src/consumer/main.meo", 'module consumer;\nimport std.console { print };\n' +
        fragment.decode() + 'void main() { print(v_ANSWER); }\n')
    run(compiler, "update", cwd=child)
    run(compiler, "build", "--locked", "--offline", cwd=child)
    require(run(compiler, "run", cwd=child) == "42", "consumer output")
    put(app / "adder/add.h", "enum { ANSWER = 7 };\n")
    result = subprocess.run([compiler, "run"], cwd=app, capture_output=True, timeout=60)
    require(result.returncode and b"InvalidReview" in result.stderr and
            (app / "generated.meo").read_bytes() == fragment, result)
    print("PASS Clang AST, pinned input, reference parity, installed consumer and rollback")


def archives(app):
    def entry(name, payload):
        header = f"{name:<16}{0:<12}{0:<6}{0:<6}{644:<8}{len(payload):<10}" + chr(96) + "\n"
        return header.encode() + payload + (b"\n" if len(payload) % 2 else b"")

    for i, tag in enumerate(("/", "/SYM64/", "__.SYMDEF", "__.SYMDEF_64")):
        bsd = tag.startswith("_")
        width = 8 if "64" in tag else 4

        def word(n):
            return n.to_bytes(width, "little" if bsd else "big")

        sym = b"answer\0"
        offset = 68 + (4 if bsd else 2)*width + len(sym) + 1
        index = (word(width*2) + word(0) + word(offset) + word(len(sym)) if bsd else
                 word(1) + word(offset)) + sym
        (app / f"input{i}.a").write_bytes(b"!<arch>\n" + entry(tag, index) + entry("one.o/", b"data"))


def release(app):
    (app / "images").mkdir()
    put(app / "before.json", '{"name":"data.bin","version":18446744073709551615}')
    put(app / "data.bin", "123456789")
    digest = hashlib.sha256(b"123456789").hexdigest()
    put(app / "after.json", '{"name":"data.bin","version":18446744073709551616,"digest":"' + digest + '"}')


def deadlines(compiler, root, sanitize):
    run(compiler, "--emit-c", HERE / "deadline.meo", root / "program.c", cwd=root)
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "deadline",
        TESTS / "memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_TEST_CHECKPOINTS",
        "-DPROCESS_ARGUMENT_PROBE")
    folder = root / "probe"
    put(folder / "expire", "")
    for step in (2, 3):
        p = subprocess.run([probe], cwd=folder, env=dict(env, MEO_TEST_EXPIRE=str(step)),
                           capture_output=True, timeout=15)
        marker = f"checkpoints={step} starts={step - 2} drops=1".encode()
        require(p.returncode == 0 and p.stdout.strip() == b"42" and marker in p.stderr and
                b"final 0" in p.stderr and b"Sanitizer" not in p.stderr and
                b"cleanup failed" not in p.stderr, p)
    (folder / "expire").unlink()
    require(run(compiler, "run", cwd=folder) == "42", "deadline retry")
    print("PASS expiry before and after launch, one owner drop and retry")


def replacement(compiler, root, sanitize):
    run(compiler, "--emit-c", HERE / "tree.meo", root / "program.c", cwd=root)
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "switch",
        HERE / "switch.c", compiler.parent / "stdlib", sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES")
    folder = root / "replacement"
    (folder / "tree").mkdir(parents=True)
    put(folder / "tree/item", "old")
    put(folder / "next", "new")
    p = subprocess.run([probe], cwd=folder, env=env, capture_output=True, timeout=20)
    require(p.returncode == 0 and p.stdout.strip() == b"42" and b"final 0" in p.stderr and
            b"Sanitizer" not in p.stderr and (folder / "prior").read_bytes() == b"old" and
            (folder / "tree/item").read_bytes() == b"new", p)
    print("PASS identity changed during enumeration, no publication and successful retry")


def resources(compiler, root, sanitize):
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "resources",
        HERE / "resources.c", compiler.parent / "stdlib", sanitize)
    folder = root / "resources-test"
    folder.mkdir()
    p = subprocess.run([probe], cwd=folder, env=env, capture_output=True, timeout=20)
    require(p.returncode == 0 and not p.stderr and (folder / "owned/keep").is_file()
            and list(folder.iterdir()) == [folder / "owned"], p)
    print("PASS provider failure, scratch collision, nonempty cleanup and retry")


def publication(compiler, root, sanitize):
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "publication",
        HERE / "publication.c", compiler.parent / "stdlib", sanitize)
    folder = root / "staging"
    folder.mkdir()
    pointer = folder / "current"
    for mode, expected in [(1, b"old"), (2, b"new"), (3, b"old"), (0, b"new")]:
        pointer.write_bytes(b"old")
        p = subprocess.run([probe, str(mode)], cwd=folder, env=env, capture_output=True, timeout=20)
        require(p.returncode == 0 and not p.stderr and list(folder.iterdir()) == [pointer] and
                pointer.read_bytes() == expected, (mode, p))
    print("PASS short writes, write plus close failure, post-commit close, collision and retry")


def rollback(compiler, app):
    pointer = app / "current.json"
    prior = pointer.read_bytes()
    digest = hashlib.sha256(expected_zip()).hexdigest()
    require(json.loads(prior) == {"sha256": digest}, prior)
    image = app / "images" / (digest + ".zip")
    require(image.read_bytes() == expected_zip(), image)
    approved = (app / "after.json").read_bytes()
    for bad in (b"{", (app / "before.json").read_bytes(), approved.replace(b"data.bin", b"oops.bin")):
        (app / "after.json").write_bytes(bad)
        p = subprocess.run([compiler, "run"], cwd=app, capture_output=True, timeout=60)
        require(p.returncode and pointer.read_bytes() == prior and image.read_bytes() == expected_zip(), p)
    (app / "after.json").write_bytes(approved)
    child = app / "build" / ("probe" + compiler.suffix)
    replica = app.parent / "second root"
    replica.mkdir()
    release(replica)
    require(run(child, cwd=replica) == "42" and (replica / "current.json").read_bytes() == prior
            and (replica / "images" / image.name).read_bytes() == image.read_bytes(), "root-dependent release")
    # A second digest must create a distinct immutable image before interruption.
    alternate = b"987654321"
    (app / "data.bin").write_bytes(alternate)
    (app / "after.json").write_bytes(approved.replace(hashlib.sha256(b"123456789").hexdigest().encode(),
                                                     hashlib.sha256(alternate).hexdigest().encode()))
    put(app / "interrupt", "stop")
    p = subprocess.run([compiler, "run"], cwd=app, capture_output=True, timeout=60)
    require(p.returncode and b"Rejected" in p.stderr and pointer.read_bytes() == prior, p)
    pending, = set((app / "images").iterdir()) - {image}
    require(hashlib.sha256(pending.read_bytes()).hexdigest() == pending.stem, pending)
    (app / "interrupt").unlink()
    require(run(child, cwd=app) == "42" and json.loads(pointer.read_bytes()) == {"sha256": pending.stem}
            and image.read_bytes() == expected_zip(), "restart after interruption")
    (app / "data.bin").write_bytes(b"123456789")
    (app / "after.json").write_bytes(approved)
    require(run(compiler, "run", cwd=app) == "42" and pointer.read_bytes() == prior, "release retry")
    print("PASS immutable ZIP, digest, pointer rollback and retry")


def recipes(app):
    # Execute only the repository's trusted generator. The consumer reads data.
    source = TESTS.parent / "tools/bind/sample_data.py"
    temp = app / "sample.txt"
    run(sys.executable, "-B", source, temp, cwd=app)
    sample = json.loads(json.loads(temp.read_bytes()))
    pairs = [[s, unicodedata.normalize("NFD", s.casefold())] for s in
             ("Stra\u00dfe", "\uac01", "\u0130", "A\u0327\u0301", "\u00c9")]
    # Fixed Unicode 17 slice. Reject host data drift and keep the original spellings.
    require([key for _, key in pairs] == ["strasse", "\u1100\u1161\u11a8", "i\u0307",
                                          "a\u0327\u0301", "e\u0301"], pairs)
    payload = dict(unicode=pairs, rules=[{"power": 64}], database=sample["database"],
                   canvas=sample["canvas"]["plan"]["steps"][:2])
    put(app / "sample.json", json.dumps(payload, sort_keys=True, separators=(",", ":")))
    return json.dumps(payload, sort_keys=True, indent=2) + "\n"


def links(compiler, app):
    # Change the inventory after a successful run, then require clean recovery.
    tree = app / "src"
    original = tree / "probe/main.meo"
    content = original.read_bytes()
    entry = tree / "alias"
    for kind in (["hard", "junction"] if os.name == "nt" else ["hard", "loop"]):
        if kind == "hard":
            os.link(original, entry)
        elif kind == "junction":
            import _winapi
            _winapi.CreateJunction(str(tree), str(entry))
        else:
            entry.symlink_to(tree, target_is_directory=True)
        try:
            p = subprocess.run([app / "build" / ("probe" + compiler.suffix)], cwd=app, capture_output=True, timeout=30)
            require(p.returncode and b"PathError" in p.stderr, p)
            require(original.read_bytes() == content, original)
        finally:
            if kind == "junction":
                os.rmdir(entry)
            else:
                entry.unlink()
    (app / "started").unlink()
    require(run(compiler, "run", cwd=app) == "42", "inventory retry")
    time.sleep(2.2)
    require(not (app / "survived").exists(), "descendant survived timeout")


def project(compiler, root, name):
    run(compiler, "create", "cli", "probe", cwd=root)
    app = root / "probe"
    put(app / "src/probe/main.meo", "module probe;\n" + (HERE / (name + ".meo")).read_text(encoding="utf-8"))
    if name == "tree":
        (app / "tree").mkdir()
        put(app / "tree/item", "old")
    if name == "profile":
        put(app / "mode", "append")
    if name == "inspect":
        inspection(compiler, app)
    if name == "recipes":
        pretty = recipes(app)
    if name == "release":
        release(app)
    if name == "index":
        archives(app)
    if name == "host":
        payload = bytes(range(256)) * 4096 + b"tail"
        (app / "large.bin").write_bytes(payload)
        put(app / "large.sha", hashlib.sha256(payload).hexdigest())
    if name in ("host", "deadline", "stream"):
        child, _ = compile_probe(SimpleNamespace(compiler=compiler, root=root), "child tool",
                                 HERE / "child.c", root, False, *(["-municode"] if os.name == "nt" else []))
        put(app / "tool.path", str(child))
    start = time.monotonic_ns()
    run(compiler, "build", cwd=app)
    built = time.monotonic_ns()
    result = run(compiler, "run", cwd=app)
    end = time.monotonic_ns()
    image = app / "build" / ("probe" + compiler.suffix)
    print(name, "build/run ms", round((built-start)/1e6, 2), round((end-built)/1e6, 2),
          "image bytes", image.stat().st_size, "project bytes",
          sum(f.stat().st_size for f in app.rglob("*") if f.is_file()))
    if name == "values":
        source = root / "minimal.c"
        run(compiler, "--emit-c", HERE / "values.meo", source, cwd=root)
        code = source.read_bytes()
        for symbol in (b"meoConfigParse", b"meo_pkg_toml_parse", b"meoDigestOpen", b"meoDigestUpdate",
                       b"meoScratchCreate", b"meoChildStart", b"meoFsSaveText"):
            require(symbol not in code, symbol)
    if name == "profile":
        require(result == lines(), result)
    elif name == "archive":
        data = (app / "image.zip").read_bytes()
        expected = expected_zip()
        require(data == expected and result == hashlib.sha256(data).hexdigest(),
                (result, len(data), len(expected), [(i, a, b) for i, (a, b) in enumerate(zip(data, expected)) if a != b][:10]))
    else:
        require(result == "42", result)
    if name == "recipes":
        require((app / "pretty.json").read_bytes() == pretty.encode(), "pretty bytes")
    if name == "release":
        rollback(compiler, app)
    if name == "host":
        links(compiler, app)
    if name == "inspect":
        consume(compiler, app)
    print("PASS installed", name, flush=True)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--compiler", type=Path, required=True)
    p.add_argument("--sanitize", action="store_true")
    p.add_argument("--projects-only", action="store_true")
    p.add_argument("names", nargs="*", default=["values", "destinations", "documents", "archive", "lifetime", "host", "inspect", "index", "release", "recipes", "profile", "boundaries", "tree", "deadline", "stream"])
    args = p.parse_args()
    compiler = args.compiler.resolve(strict=True)
    for name in args.names:
        with tempfile.TemporaryDirectory(prefix="phase20 project ") as tmp:
            root = Path(tmp).resolve()
            project(compiler, root, name)
            if not args.projects_only and name == "documents":
                probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "toml-input",
                    HERE / "toml_input.c", compiler.parent / "stdlib", args.sanitize)
                p = subprocess.run([probe], cwd=root, env=env, capture_output=True, timeout=15)
                require(p.returncode == 0 and not p.stderr, p)
                print("PASS malformed TOML UTF-8 position and retry", flush=True)
            if not args.projects_only and name == "lifetime":
                resources(compiler, root, args.sanitize)
            if not args.projects_only and name == "release":
                publication(compiler, root, args.sanitize)
            if not args.projects_only and name == "profile":
                profile(compiler, root, root / "probe", args.sanitize)
            elif not args.projects_only and name == "deadline":
                deadlines(compiler, root, args.sanitize)
            elif not args.projects_only and name == "tree":
                replacement(compiler, root, args.sanitize)
            elif not args.projects_only and name not in ("host", "inspect", "index", "release", "recipes"):
                allocations(compiler, root, name, args.sanitize)


if __name__ == "__main__":
    main()
