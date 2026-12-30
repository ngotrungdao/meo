"""Offline delivery of a generated package, its transitive native provider and a real app."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from unittest.mock import patch
import zipfile

from tests.interop.providers.native_analysis_tests import _server, _update, test_uri
from tests.interop.bindings.native_author_tests import VALUE, binding, require
from tests.interop.projects.native_delivery_tests import WINDOWS, MAC, put, run
from tests.interop.bindings.native_generation_tests import Project, tree
from tests.interop.projects.native_project_tests import digest, indexed_archive, published
from tests.interop.projects.native_publication_tests import isolated, Review, encode, commit
from tests.interop.projects.native_thin_fixture import thin_archive
from tests.interop.abi import native_frozen_clients

LEAF, BRIDGE = (["meoleaf.dll", "meofront.dll"] if WINDOWS else
                ["libmeoleaf.dylib", "libmeofront.dylib"] if MAC else
                ["libmeoleaf.so", "libmeofront.so"])
CHOICES = dict(bundle_answer=binding(VALUE), front_amount=binding(VALUE))


def providers(tool, package, base):
    target = tool.platform
    leaf, front = base / target, package / target
    for path in (front, leaf):
        path.mkdir()
    flags = tool.flags if WINDOWS else ["-fPIC"]
    for folder, name, value in ((leaf, LEAF, "20"), (front, BRIDGE, "leaf_amount() + 2")):
        source = "int leaf_amount(void);\n" if folder == front else ""
        export = "__declspec(dllexport) " if WINDOWS else ""
        symbol = "front_amount" if folder == front else "leaf_amount"
        put(folder / "lib.c", source + export + f"int {symbol}(void) {{ return {value}; }}\n")
        mode = (["-shared", "--ld-path=" + str(tool.cc.parent / "ld.lld.exe"), "-rtlib=libgcc"]
                if WINDOWS else ["-dynamiclib", "-install_name", "@loader_path/" + name]
                if MAC else ["-shared", "-Wl,-soname," + name])
        run(tool.cc, *flags, *mode, "lib.c", *([leaf / LEAF] if folder == front else []),
            "-o", name, cwd=folder)
    put(leaf / "point.c", "int bonus(void) { return 3; }\n")
    run(tool.cc, *flags, "-c", "point.c", "-o", "point.o", cwd=leaf)
    sym = b"_bonus" if MAC else b"bonus"
    # A thin reference to an indexed container, with another archive inside.
    obj = (leaf / "point.o").read_bytes()
    regular = indexed_archive([obj], [(sym, 0)])
    nested = indexed_archive([regular], [(sym, 0)])
    (leaf / "nested.a").write_bytes(nested)
    (leaf / "points.a").write_bytes(thin_archive([("nested.a", nested)], symbols=[sym]))


def fixture(compiler, root):
    p = Project(compiler, root, "adapter", "api.h", "answer.c",
                "module adapter;\npublic int64 verify() { unsafe { return bundle_answer()+front_amount(); } }\n")
    tool = Review(compiler, root)
    base = root / "base"
    (base / "src/base").mkdir(parents=True)
    put(base / "src/base/main.meo", 'module base;\nextern "C" c_int leaf_amount();\n')
    providers(tool, p.pkg, base)
    for pkg, weight in ((p.pkg, 4), (base, 5)):
        for folder, value in (("private", weight), ("second", 999)):
            (pkg / folder).mkdir()
            put(pkg / folder / "config.h", f"#define WEIGHT {value}\n")
        put(pkg / "NOTICE", f"Redistributable {pkg.name} sample\n")
    settings = 'include_dirs=["private","second"]\n'
    put(base / "side.h", "int side_amount(void);\nint leaf_amount(void);\n")
    put(base / "side.c", "#include <config.h>\nint side_amount(void) { return WEIGHT; }\n")
    put(base / "meo.toml", '[package]\nname="base"\nkind="library"\n[native]\n'
        'source="side.h"\nlinked_symbols=["leaf_amount"]\nheaders=["side.h"]\nunits=["side.c"]\n' + settings +
        'libraries=["{target}/points.a","{target}/' + LEAF + '"]\n')
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text() + settings + 'linked_symbols=["front_amount"]\nlibraries=["{target}/' + BRIDGE + '"]\n'
        '[dependencies]\nbase={path="../base"}\n')
    put(p.pkg / "VERSION", "2.1.0\n")
    put(p.pkg / "api.h", "int bundle_answer(void);\nint front_amount(void);\n")
    put(p.pkg / "answer.c", """#include <stdio.h>
#include <config.h>
#include "api.h"
int front_amount(void);
int side_amount(void);
int bonus(void);
int bundle_answer(void) {
    FILE *file = fopen("data/answer.txt", "rb");
    if (!file) return -1;
    int value = fgetc(file);
    if (fclose(file) || value < '0' || value > '9') return -2;
    return bonus() + side_amount() + WEIGHT + (value - '0');
}
""")
    run(compiler, "create", "cli", "consumer", cwd=root)
    app = root / "consumer"
    with (app / "meo.toml").open("a") as f:
        f.write('\n[dependencies]\nadapter={path="../adapter"}\n')
    put(app / "src/consumer/main.meo", "module consumer;\nimport std.console { print };\n"
        "import adapter as api;\nvoid main() { print(api.verify()); }\n")
    (app / "src/consumer_test").mkdir()
    put(app / "src/consumer_test/value.meo", "module consumer_test;\nimport adapter as api;\n"
        "public bool test_value() { return api.verify() == 42; }\n")
    (app / "data").mkdir()
    put(app / "data/answer.txt", "8\n")
    put(root / "delivery.json", json.dumps(dict(project="consumer", assets=["consumer/data/answer.txt"],
                                                notices=["adapter/NOTICE", "base/NOTICE"])))
    run(compiler, "update", cwd=app)
    return p, tool.platform


def environment(env, app):
    return dict(env, LD_LIBRARY_PATH=str(app / "build")) if sys.platform == "linux" else env


def trace(compiler, app, env):
    # Capture the driver's own ordered input notes on a controlled C failure.
    source = app.parent / "adapter/answer.c"
    before = source.read_bytes()
    saved = published(app)
    try:
        source.write_bytes(b"int plan_control(void);\n" + before.replace(b"return bonus()", b"return plan_control() + bonus()"))
        bad = subprocess.run([compiler, "build", "--offline", "--locked"], cwd=app, env=env,
                             capture_output=True, text=True, timeout=90)
        require(bad.returncode and "plan_control" in bad.stderr and saved == published(app), bad)
        lines = re.findall(r"^  (source|header|library|unit)(?: [0-9]+)?: (.+)$", bad.stderr, re.M)
        return [[kind, Path(name).relative_to(app.parent).as_posix()] for kind, name in lines
                if Path(name).is_relative_to(app.parent)]
    finally:
        source.write_bytes(before)


def baseline(p, target, env):
    folder = p.root.parent / "hand"
    for name in ("consumer", "adapter", "base"):
        shutil.copytree(p.root / name, folder / name)
    pkg, app = folder / "adapter", folder / "consumer"
    put(pkg / "bindings.h", "int bundle_answer(void);\nint front_amount(void);\n")
    put(pkg / "bindings.c", '#include "api.h"\n#include "bindings.h"\n')
    put(pkg / "src/adapter/bindings.meo", 'module adapter;\nextern "C" c_int bundle_answer();\nextern "C" c_int front_amount();\n')
    for name, provider in (("base", LEAF), ("adapter", BRIDGE)):
        (app / "build").mkdir(exist_ok=True)
        shutil.copyfile(folder / name / target / provider, app / "build" / provider)
    env = environment(env, app)
    run(p.compiler, "build", "--locked", "--offline", cwd=app, env=env)
    require(run(p.compiler, "run", cwd=app, env=env) == "42", "handwritten graph")
    plan = trace(p.compiler, app, env)
    print("PASS handwritten graph", target, plan, flush=True)
    return plan


def inspect_graph(p, target):
    report = p.inspect(CHOICES, "--delivery", "delivery.json")
    graph = report["delivery"]
    front = "adapter/" + target + "/" + BRIDGE
    require(graph["providers"][front]["imports"] == [LEAF], "transitive loader metadata")
    required = graph["providers"][front]["required"]
    require(any(("_leaf_amount" if MAC else "leaf_amount") in items for items in required.values()), required)
    require(graph["members"] == {f"base/{target}/points.a": [f"base/{target}/nested.a"]}, "member graph")
    p.review(CHOICES)
    return json.loads(p.approved.read_bytes())


def extract(p, folder):
    pointer = json.loads((p.out / "current.json").read_bytes())
    archive = p.out / pointer["archive"]
    require(digest(archive) == pointer["archive_sha256"], "archive mismatch")
    with zipfile.ZipFile(archive) as z:
        z.extractall(folder)
    expected = pointer["receipt_sha256"]
    require(digest(folder / "receipt.json") == expected, "receipt mismatch")
    p.tool("verify-release", folder, "--digest", expected)
    p.tool("verify-release", folder, "--digest", "0" * 64, error="trusted SHA-256")
    asset = folder / "consumer/data/answer.txt"
    data = asset.read_bytes()
    asset.write_bytes(b"9\n")
    p.tool("verify-release", folder, "--digest", expected, error="answer.txt")
    asset.write_bytes(data)
    require(tree(folder) == tree(p.out / pointer["image"]), "ZIP and workspace differ")
    return dict(receipt=expected, archive=pointer["archive_sha256"], bundle_bytes=archive.stat().st_size,
                copied_bytes=sum(path.stat().st_size for path in folder.rglob("*") if path.is_file()),
                runtime_bytes=sum(path.stat().st_size for path in (folder / "consumer/build").rglob("*")
                                  if path.is_file()))


def consume(compiler, folder, env, plan):
    app = folder / "consumer"
    env = environment(env, app)
    before = tree(folder)
    path = app / "src/consumer/main.meo"
    run(compiler, "check", cwd=app, env=env)
    with _server(compiler, app, env) as client:
        uri = test_uri(path)
        errors = _update(client, uri, 1, path.read_text(encoding="utf8"))
        require(not errors and not _update(client, uri, 1, None), errors)
    require(before == tree(folder), "analysis wrote into consumer")
    run(compiler, "build", "--locked", "--offline", cwd=app, env=env)
    require(run(compiler, "run", cwd=app, env=env) == "42", "release answer")
    run(compiler, "build", "--debug", cwd=app, env=env)
    exe = "consumer" + compiler.suffix
    require(run(app / "build/debug" / exe, cwd=app, env=env) == "42", "debug answer")
    tests = run(compiler, "test", cwd=app, env=env)
    require("PASS consumer_test::test_value" in tests, tests)
    current = trace(compiler, app, env)
    require(len(current) == 8 and current == plan, (current, plan))
    runtime = app / "build" / LEAF
    saved = runtime.rename(runtime.with_suffix(".missing"))
    try:
        bad = subprocess.run([app / "build" / exe], cwd=app, env=env,
                             capture_output=True, timeout=30)
        require(bad.returncode != 0 and not bad.stdout, "missing dependency loaded from outside the app")
    finally:
        saved.rename(runtime)
    require(run(app / "build" / exe, cwd=app, env=env) == "42", "restore runtime")
    print("PASS relocated lock, LSP, release, run, debug, test, ordered plan and missing provider", flush=True)


def library(compiler, folder, env):
    from tests.stdlib.packages.package_independence_tests import package, consume as link_client
    bridge = package(folder, "bridge", 'import adapter; export "C" int64 total() { return adapter.verify(); }',
                     ["adapter"])
    bundle = Path(run(compiler, "build", cwd=bridge, env=env).splitlines()[-1])
    # Deploy into a separate directory, leaving the immutable published version alone.
    copied = folder / "client"
    shutil.copytree(bundle, copied)
    shutil.copytree(folder / "consumer/data", copied / "data")
    for name in (LEAF, BRIDGE):
        shutil.copyfile(folder / "consumer/build" / name, copied / name)
    client = dict(env, LD_LIBRARY_PATH=str(copied)) if sys.platform == "linux" else env
    with patch.dict(os.environ, client, clear=True):
        link_client(folder, compiler, compiler.parent / "llvm/bin" / ("clang" + compiler.suffix),
                    copied, expected=42)
    print("PASS generated graph library and separate C consumer", flush=True)


def rollback(p, target, approved):
    from tests.interop.projects.native_publication_tests import interrupted
    before = tree(p.out)
    root = p.root
    errors = []

    def intact():
        require(tree(p.out) == before and not list(p.out.glob(".stage-*")), "changed prior publication")

    def reject(layer, file, data, message):
        saved = file.read_bytes()
        try:
            if data is None:
                file.unlink()
            else:
                file.write_bytes(data)
            p.generate(error=message)
            intact()
            errors.append(layer)
        finally:
            file.write_bytes(saved)

    folder = root / "base" / target
    recipe = root / "delivery.json"
    options = json.loads(recipe.read_bytes())
    asset = root / "consumer/data/answer.txt"
    member = folder / "nested.a"
    reject("member", member, member.read_bytes()[:-1] + bytes([member.read_bytes()[-1] ^ 1]), "nested.a")
    reject("library", folder / LEAF, (p.pkg / target / BRIDGE).read_bytes(), LEAF)
    reject("symbol", folder / LEAF, (folder / LEAF).read_bytes().replace(b"leaf_amount", b"leaf_broken"),
           "missing transitive symbol")
    reject("wrong target", folder / LEAF, b"not a host library", LEAF)
    reject("missing asset", asset, None, "answer.txt")
    reject("notice", p.pkg / "NOTICE", b"revised\n", "NOTICE")
    reject("source", root / "base/src/base/main.meo", b"module base;\n", "main.meo")
    reject("lock", root / "consumer/meo.lock", b"format = 1\n", "meo.lock")
    reject("case collision", recipe, json.dumps(dict(options, assets=options["assets"] +
           ["consumer/data/ANSWER.txt"])).encode(), "collision")
    accent = root / "consumer/data/caf\u00e9.txt"
    accent.write_bytes(b"reviewed")
    reject("Unicode collision", recipe, json.dumps(dict(options, assets=options["assets"] +
           ["consumer/data/caf\u00e9.txt", "consumer/data/CAFE\u0301.txt"])).encode(), "collision")
    accent.unlink()
    reject("escape", recipe, json.dumps(dict(options, assets=["consumer/../unrelated"])).encode(),
           "invalid release path")
    manifest = root / "base/meo.toml"
    reject("missing transitive", manifest, manifest.read_bytes().replace(
        (',"{target}/' + LEAF + '"').encode(), b""), "missing transitive provider")
    shutil.copyfile(p.pkg / target / BRIDGE, folder / BRIDGE)
    reject("conflict", manifest, manifest.read_bytes().replace(LEAF.encode(), BRIDGE.encode()),
           "conflicting provider")
    reject("bitcode", folder / "points.a", b"BC\xc0\xde" + bytes(40), "bitcode")
    if WINDOWS:
        from tests.stdlib.packages.package_build_tests import junction
        folder = asset.parent
        renamed = folder.rename(folder.with_name("saved"))
        try:
            with junction(folder, root.parent / "hand/consumer/data"):
                p.generate(error="release links")
                intact()
                errors.append("link")
        finally:
            renamed.rename(folder)
    else:
        renamed = asset.rename(asset.with_suffix(".saved"))
        try:
            asset.symlink_to(root.parent / "hand/consumer/data/answer.txt")
            p.generate(error="release links")
            intact()
            errors.append("link")
        finally:
            asset.unlink(missing_ok=True)
            renamed.rename(asset)

    if os.environ.get("MEO_TEST_AUTHOR"):
        with patch.dict(os.environ, MEO_BIND_FAIL_RECEIPT="1"):
            p.generate(error="controlled receipt failure")
        intact()
    else:
        write = Path.write_bytes

        def fail(path, data):
            if path.name == "receipt.json":
                raise OSError("controlled receipt failure")
            return write(path, data)

        try:
            with patch.object(Path, "write_bytes", fail):
                commit(Review(p.compiler, root), p.entry, approved, p.out, encode)
        except OSError as exc:
            require("controlled receipt failure" in str(exc), exc)
            intact()
        else:
            raise RuntimeError("missed receipt write")
    interrupted(p, approved, intact)
    print("PASS rejected changes, write failure and interrupted publication", errors, flush=True)
    return errors + ["write", "interrupt"]


def create_install(compiler, root):
    """Extract the installed build payload without author scripts or repository files."""
    from distribution import verify_install
    from release_archive import payload, host, link_record
    import tarfile

    archive = root / "install.tar"
    dest = root / "installed"
    expected = verify_install(compiler.parent)
    with tarfile.open(archive, mode="w") as writer:
        for name, source in payload(compiler.parent, host()):
            if source.is_symlink():
                link_record(name, os.readlink(source))
            writer.add(source, name, recursive=False)
    dest.mkdir()
    with tarfile.open(archive) as reader:
        # Entries come only from this run's installed payload. Older Apple
        # Python versions have no tarfile extraction filter.
        reader.extractall(dest, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))
    archive.unlink()
    require(verify_install(dest) == expected, "installation changed")
    print("PASS extracted build installation", flush=True)
    return dest / compiler.name


def check(compiler, work, install):
    from tests.interop.projects.native_publication_tests import invalidation

    env = isolated(work)
    p, target = fixture(compiler, work / "author")
    plan = baseline(p, target, env)
    approved = inspect_graph(p, target)
    p.generate()
    folder = work / "extracted copy"
    results = extract(p, folder)
    client = create_install(compiler, work) if install else compiler
    consume(client, folder, env, plan)
    library(client, folder, env)
    failures = rollback(p, target, approved)
    # The old ZIP remains independently usable after an interrupted commit.
    prior = work / "prior"
    require(extract(p, prior) == results, "prior publication changed")
    app = prior / "consumer"
    require(run(client, "run", cwd=app, env=environment(env, app)) == "42", "prior release")
    p.root.rename(work / "moved")
    moved = work / "moved"
    out = moved / "published"
    run(sys.executable, "-B", str(TESTS.parent / "scripts/native_review.py"),
        "--compiler", compiler, "--root", moved, "generate-package", p.entry, out,
        "--review", moved / "approved.json", cwd=moved)
    pointer = json.loads((out / "current.json").read_bytes())
    require(pointer["archive_sha256"] == results["archive"] and pointer["receipt_sha256"] == results["receipt"]
            and digest(out / pointer["archive"]) == results["archive"], "regeneration changed release")
    print("PASS byte-identical archive after relocation and publication recovery", flush=True)
    with patch.dict(os.environ, env, clear=True):
        frozen = work / "frozen"
        frozen.mkdir()
        native_frozen_clients.check(client, frozen)
    invalidation(compiler, work / "single")
    return dict(results, plan=plan, target=target, failures=failures, extracted_install=install,
                frozen_clients=["C", "C++"], reproduced=True, answer=42)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--reuse-install", action="store_true", help="development check only")
    args = parser.parse_args()
    if WINDOWS:
        import ctypes
        ctypes.windll.kernel32.SetErrorMode(0x8003)  # No loader dialogs on the missing-DLL control.
    with tempfile.TemporaryDirectory(prefix="meo167-") as temp:
        result = check(args.compiler.resolve(strict=True), Path(temp).resolve(), not args.reuse_install)
    print(json.dumps(result), flush=True)
    if args.report:
        args.report.write_bytes(encode(result))
