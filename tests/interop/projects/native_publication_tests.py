"""Regenerate, package and consume the Phase 15 samples with the installed compiler."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
from collections import Counter
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from unittest.mock import patch
import zipfile

from tests.distribution.release.check_release_candidate import clean_env
from tests.interop.providers.native_analysis_tests import _server, _update, test_uri
from tests.interop.bindings.native_author_tests import VALUE, binding, require
from tests.interop.bindings.native_generation_tests import Project, ROOT, SQLITE, put, run, sqlite_project, tree
from tests.interop.projects.native_project_tests import digest, published

from native_package import commit
from native_review import Review, encode

HOST = {"win32": "windows", "linux": "linux", "darwin": "macos"}[sys.platform]
MODULES = ("database", "canvas", "widgets")


def interrupted(p, approved, intact):
    """Interrupt both single-package and graph publication at the commit point."""
    if os.environ.get("MEO_TEST_AUTHOR"):
        with patch.dict(os.environ, MEO_BIND_INTERRUPT_PUBLICATION="1"):
            p.generate(error="interrupted before pointer")
        intact()
        return
    replace = os.replace

    def interrupt(src, dst):
        if Path(dst) == p.out / "current.json":
            raise KeyboardInterrupt
        replace(src, dst)

    try:
        with patch.object(os, "replace", interrupt):
            commit(Review(p.compiler, p.root), p.entry, approved, p.out, encode)
    except KeyboardInterrupt:
        intact()
    else:
        raise RuntimeError("interruption did not reach the publication pointer")


def invalidation(compiler, root):
    """Exercise the real publication transaction, including the final rename window."""
    p = Project(compiler, root, "meter", "meter.h", "meter.c",
                "module meter;\npublic int64 verify() { unsafe { return answer(); } }\n")
    put(p.pkg / "VERSION", "1.0\n")
    put(p.pkg / "meter.h", "int answer(void);\n")
    put(p.pkg / "meter.c", '#include "meter.h"\nint answer(void) { return AMOUNT; }\n')
    manifest = p.pkg / "meo.toml"
    put(manifest, manifest.read_text() + "defines={AMOUNT=42}\n")
    choices = dict(answer=binding(VALUE))
    p.inspect(choices)
    p.review(choices)
    original, _ = p.generate()
    app, result = p.consumer(original)
    require(result == ["42"], result)
    prior = tree(p.out), published(app)
    approved = json.loads(p.approved.read_bytes())

    def intact():
        require((tree(p.out), published(app)) == prior and not list(p.out.glob(".stage-*")),
                "failed generation changed publication or left staging files")

    # Change each input independently, always replaying the same approved review.
    failures = {}
    for name, path, changed, field in (
            ("header", p.pkg / "meter.h", b"int answer(void);\n/* revised */\n", "meter.h"),
            ("define", manifest, manifest.read_bytes().replace(b"42", b"43"), "defines"),
            ("unit", p.pkg / "meter.c", b"int answer(void) { return 41; }\n", "meter.c"),
            ("version", p.pkg / "VERSION", b"2.0\n", "provider")):
        before = path.read_bytes()
        path.write_bytes(changed)
        try:
            p.generate(error=field)
            intact()
            failures[name] = field
        finally:
            path.write_bytes(before)
    # Run a private copy of the author tool with a different generator revision.
    tools = root / "tools"
    shutil.copytree(ROOT / "scripts", tools, ignore=shutil.ignore_patterns("__pycache__"))
    with (tools / "native_bindings.py").open("ab") as f:
        f.write(b"\n# next generator revision\n")
    run(sys.executable, "-B", tools / "native_review.py", "--root", root, "--compiler", compiler,
        "generate-package", p.entry, p.out, "--review", p.approved, cwd=root, error='"tools"')
    intact()
    failures["tool"] = "tools"

    interrupted(p, approved, intact)
    fresh, _ = p.generate()
    require(fresh != original and tree(fresh) == tree(original) and
            run(compiler, "run", cwd=app) == "42", "could not recover")
    print("PASS invalidation, interrupted pointer replacement and clean retry", flush=True)
    return dict(rejected=failures, interrupted_before_pointer=True, recovered=42)


def author(module, compiler, root, inputs):
    if module == "database":
        p, choices = sqlite_project(compiler, root, inputs / "sqlite-amalgamation-3550000.zip", SQLITE)
    elif module == "canvas":
        from tests.interop.providers import native_nuklear_tests as nk
        p = Project(compiler, root, module, "panel.h", "provider.c", nk.source("api.meo"))
        choices = nk.prepare(p, inputs / "phase15.1/inputs/nuklear.h")
    else:
        from tests.interop.providers import native_lvgl_tests as lv
        p = Project(compiler, root, module, "tree.h", "provider.c", lv.source("api.meo"))
        vendor, objects = root / "lvgl", root / "objects"
        lv.extract(inputs / "phase15.1/upstream/lvgl.tar.gz", vendor)
        lv.build(compiler, vendor, objects)
        choices = lv.prepare(p, vendor, objects)
    report = p.inspect(choices)
    p.review(choices)
    image, rows = p.generate()
    require(set(choices) == set(rows), "unaccounted binding decision")
    return p, image, report, rows


def application(module):
    if module == "database":
        main = "import std.console { print };\nimport database as api;\nvoid main() { print(api.verify()); }\n"
        test = "import database as api;\npublic bool test_sample() { return api.verify() == 42; }\n"
    elif module == "canvas":
        from tests.interop.providers import native_nuklear_tests as nk
        main = nk.source("main.meo").split("module consumer;\n", 1)[1]
        test = ("import canvas as ui;\npublic bool test_sample() {\n"
                "    own ui.Panel panelOwner = new ui.Panel();\n"
                '    return panelOwner.frame(5, 5, false, 0, 0) == 0 && panelOwner.text() == "";\n}\n')
    else:
        from tests.interop.providers import native_lvgl_tests as lv
        main = lv.source("main.meo").split("module consumer;\n", 1)[1]
        test = ("import widgets as ui;\nint64 increment(int64 countValue) { return countValue + 1; }\n"
                "public bool test_sample() { return ui.counter(increment, false) == 1; }\n")
    return "module consumer;\n" + main, "module consumer_test;\n" + test


def isolated(folder):
    env = clean_env(None)
    empty = folder / "empty"
    empty.mkdir()
    env["PATH"] = str(Path(os.environ["SystemRoot"]) / "System32" if os.name == "nt" else empty)
    for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH", "CC", "CXX",
                "PYTHONPATH", "PYTHONHOME", "AR", "CFLAGS", "LDFLAGS"):
        env.pop(key, None)
    for command in ("python", "python3", "gcc", "clang", "cc", "ar"):
        require(not shutil.which(command, path=env["PATH"]), "unexpected consumer tool " + command)
    return env

def bundle(p, image, report, env, archive):
    stage = p.root / "sample"
    stage.mkdir()
    shutil.copytree(image, stage / p.module)
    shutil.copyfile(p.pkg / "VERSION", stage / p.module / "VERSION")
    shutil.copyfile(image.parent / "bindings.json", stage / "bindings.json")
    shutil.copyfile(p.author, stage / "decisions.json")
    run(p.compiler, "create", "cli", "consumer", cwd=stage, env=env)
    app = stage / "consumer"
    manifest = app / "meo.toml"
    put(manifest, manifest.read_text() + f'\n[dependencies]\n{p.module}={{path="../{p.module}"}}\n')
    main, test = application(p.module)
    put(app / "src/consumer/main.meo", main)
    (app / "src/consumer_test").mkdir()
    put(app / "src/consumer_test/sample.meo", test)
    run(p.compiler, "update", cwd=app, env=env)
    require((app / "meo.lock").is_file(), "missing local dependency lock")
    version = report["provider"]["version"]
    hint = ("The GUI example writes a text PPM image followed by the final counter value 1. "
            "Input is scripted and the example needs no window.\n" if p.module != "database" else
            "The SQLite query prints diagnostic counters followed by the answer 42.\n")
    put(stage / "README.md", f"# Meo {p.module} sample\n\nProvider {version} for {report['target']}.\n"
        "Extract the entire archive together. Use the matching Meo installation. "
        "From the consumer directory run\n\n"
        "\x60\x60\x60text\nmeo check\nmeo build --locked --offline\nmeo run\nmeo test\n\x60\x60\x60\n\n" + hint +
        "\nThe local lock records the dependency graph. Compare the ZIP digest with the "
        "published report before building. The receipt records the reviewed files and version.\n")
    receipt = dict(module=p.module, version=version, target=report["target"],
                   review=json.loads(p.approved.read_bytes())["review_id"], files=tree(stage))
    put(stage / "receipt.json", encode(receipt).decode())
    with zipfile.ZipFile(archive, "w") as z:
        for path in sorted(tree(stage)):
            item = zipfile.ZipInfo(path)
            item.create_system = 3
            item.external_attr = 0o100644 << 16
            z.writestr(item, (stage / path).read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    return receipt


def verify_receipt(folder, expected):
    actual = json.loads((folder / "receipt.json").read_bytes())
    require(actual == expected, "different review receipt")
    for path, sha in expected["files"].items():
        src = folder / path
        require(src.is_file() and digest(src) == sha, f"{path}: missing or changed provider file")
    require((folder / expected["module"] / "VERSION").read_text().strip() == expected["version"],
            "provider version does not match the review")


def result(module, text):
    if module == "database":
        lines = text.splitlines()
        require(len(lines) == 12 and lines[:8] == ["3055000", "true", "true", "0", "true", "false", "0", "true"]
                and int(lines[8]) > 0 and lines[9:] == ["0", "0", "42"], lines)
        return dict(sqlite_peak=int(lines[8]), sqlite_final=0, answer=42)
    if module == "widgets":
        from tests.interop.providers.native_lvgl_tests import frame
    else:
        from tests.interop.providers.native_nuklear_tests import frame
    return frame(text)


def consume(compiler, folder, archive, receipt, env, desktop):
    module = receipt["module"]
    with zipfile.ZipFile(archive) as z:
        z.extractall(folder)
    verify_receipt(folder, receipt)
    app, pkg = folder / "consumer", folder / module
    path = app / "src/consumer/main.meo"
    before = tree(folder)
    run(compiler, "check", cwd=app, env=env)
    with _server(compiler, app, env) as client:
        uri = test_uri(path)
        errors = _update(client, uri, 1, path.read_text(encoding="utf8"))
        require(not errors and not _update(client, uri, 1, None), errors)
    require(before == tree(folder), "analysis modified the extracted sample")
    start = time.monotonic()
    release = subprocess.run([compiler, "build", "--locked", "--offline"], cwd=app, text=True,
                             capture_output=True, env=dict(env, MEO_TRACE_NATIVE_BYTES="1"), timeout=180)
    ms = round((time.monotonic() - start) * 1000, 2)
    sizes = re.findall(r"^MEO generated C bytes: (\d+)$", release.stderr, re.M)
    require(release.returncode == 0 and len(sizes) == 1, release.stderr[:1000])
    exe = app / "build" / ("consumer" + compiler.suffix)
    metrics = dict(clean_build_ms=ms, generated_c_bytes=int(sizes[0]), executable_bytes=exe.stat().st_size)
    output = result(module, run(compiler, "run", cwd=app, env=env))
    run(compiler, "build", "--debug", cwd=app, env=env)
    debug = app / "build/debug" / exe.name
    other = result(module, run(debug, cwd=app, env=env))
    if module == "database":
        metrics.update(output)
    else:
        require(output == other, "debug frame differs")
        metrics["rgb_sha256"] = hashlib.sha256(output).hexdigest()
        metrics["desktop"] = None
        if desktop:
            from tests.interop.projects.native_desktop import desktop as present
            if module == "widgets":
                from tests.interop.providers.native_lvgl_tests import frame
                size = (320, 240)
            else:
                from tests.interop.providers.native_nuklear_tests import frame
                size = (280, 150)
            metrics["desktop"] = present(exe, app, folder, output, *size, frame)
    tests = run(compiler, "test", cwd=app, env=env)
    require("PASS consumer_test::test_sample" in tests, tests[-300:])
    # The application lock describes dependencies. The release receipt separately
    # pins the exact provider and version shipped to this host.
    saved = published(app)
    provider = {"database": "sqlite3.c" if os.name == "nt" else "provider.a",
                "canvas": "provider.c", "widgets": "tree.a"}[module]
    for name in ("VERSION", provider):
        file = pkg / name
        old = file.read_bytes()
        file.write_bytes(b"#error changed provider\n" if name.endswith(".c") else b"changed\n")
        try:
            try:
                verify_receipt(folder, receipt)
            except RuntimeError as error:
                require(name in str(error), str(error))
            else:
                raise RuntimeError("accepted a modified provider")
            if name == provider:
                run(compiler, "build", "--locked", "--offline", cwd=app, env=env, error=provider)
                require(saved == published(app), "failed deployment replaced artifacts")
        finally:
            file.write_bytes(old)
    verify_receipt(folder, receipt)
    restored = result(module, run(exe, cwd=app, env=env))
    require(module == "database" or restored == output, "lost prior executable")
    print("PASS", module, "read-only analysis, offline release, run, debug, test and rollback", ms, flush=True)
    return metrics, output


def compare(left, right, label):
    if left != right:
        keys = sorted(k for k in set(left) | set(right) if left.get(k) != right.get(k))
        raise RuntimeError((label, "relocation changed", keys[:20]))


def publish(module, args, root, env, incoming):
    first = None
    for location in ("first", "relocated author/build"):
        p, image, report, rows = author(module, args.compiler, root / location, args.inputs)
        archive = p.root / (module + ".zip")
        receipt = bundle(p, image, report, env, archive)
        if first is None:
            first = p, image, report, rows, receipt, archive
        else:
            compare(tree(first[1].parent), tree(image.parent), "generated image")
            compare(first[2], report, "inspection")
            compare(first[4]["files"], receipt["files"], "shipped inputs")
            require(first[0].approved.read_bytes() == p.approved.read_bytes() and
                    digest(first[5]) == digest(archive), "review or ZIP changed after relocation")
    p, image, report, rows, receipt, archive = first
    print("PASS identical relocated reviews, images and ZIP", module, digest(archive), flush=True)
    metrics, output = consume(args.compiler, root / "extracted", archive, receipt, env, args.desktop)
    if module == "canvas":
        from tests.interop.providers import native_nuklear_tests as nk
        metrics["probes"] = nk.checked(p, image, output, args.sanitize)
    if module == "widgets":
        from tests.interop.providers import native_lvgl_tests as lv
        vendor = p.root / "lvgl"
        objects = p.root / "objects"
        if args.sanitize:
            objects = p.root / "instrumented"
            lv.build(args.compiler, vendor, objects, True)
        metrics["probes"] = lv.probes(p, image, vendor, objects, output, args.sanitize)
    generated = [image / "bindings.c", image / "bindings.h", image / f"src/{module}/bindings.meo"]
    extra = {"canvas": [image / "operations.h", image / "panel.h"],
             "widgets": [p.root / "calls.h", p.root / "registry.h"]}.get(module, [])
    metrics.update(review=receipt["review"], version=receipt["version"], target=receipt["target"],
                   generated_bytes={path.name: path.stat().st_size for path in generated + extra},
                   decisions=dict(Counter(r["outcome"] for r in rows.values())),
                   package_bytes=sum(f.stat().st_size for f in image.rglob("*") if f.is_file()),
                   archive_bytes=archive.stat().st_size, archive_sha256=digest(archive))
    shutil.copyfile(archive, incoming / archive.name)
    return metrics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--inputs", type=Path, required=True, help="local dist directory with pinned sources")
    parser.add_argument("--output", type=Path, required=True, help="fresh directory for verified ZIPs and report")
    parser.add_argument("--sample", choices=(*MODULES, "control", "all"), default="all")
    parser.add_argument("--desktop", action="store_true")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    if args.sanitize and os.name == "nt":
        parser.error("sanitizers require POSIX Clang")
    if args.output.exists():
        parser.error("output already exists")
    args.compiler = args.compiler.resolve(strict=True)
    args.inputs = args.inputs.resolve(strict=True)
    args.output = args.output.resolve()
    args.output.parent.mkdir(parents=True, exist_ok=True)
    os.environ.pop("MEO_CLANG", None)
    os.environ["ZERO_AR_DATE"] = "1"
    install = args.compiler.parent
    data = dict(host=HOST, compiler=digest(args.compiler), sanitized=args.sanitize,
                installed_bytes=sum(f.stat().st_size for f in install.rglob("*") if f.is_file()))
    with tempfile.TemporaryDirectory(dir=args.output.parent, prefix=".publishing-") as temp:
        incoming = Path(temp) / "verified"
        incoming.mkdir()
        with tempfile.TemporaryDirectory(prefix="meo delivery ") as tmp:
            root = Path(tmp).resolve()
            env = isolated(root)
            if args.sample in ("control", "all"):
                data["control"] = invalidation(args.compiler, root / "control")
            for name in MODULES:
                if args.sample in (name, "all"):
                    data[name] = publish(name, args, root / name, env, incoming)
        require(not root.exists(), "author or consumer staging survived cleanup")
        (incoming / "report.json").write_bytes(encode(data))
        incoming.rename(args.output)
    print("PASS verified samples", args.output, flush=True)


if __name__ == "__main__":
    main()
