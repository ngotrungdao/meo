"""Installed author and consumer tests. Python is only the outside test oracle."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
from unittest.mock import patch
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile

from tests.interop.bindings.native_author_tests import VALUE, binding, require
from tests.interop.projects.native_bundle_tests import create_install
from tests.interop.bindings.native_generation_tests import Project, tree, put, run
from tests.interop.projects.native_publication_tests import Review, bundle, consume, isolated
from native_contracts import draft_decisions
from native_author import review_document
from native_bindings import render

SAMPLES = {"canvas": "phase15.1/inputs/nuklear.h", "database": "sqlite-amalgamation-3550000.zip",
           "widgets": "phase15.1/upstream/lvgl.tar.gz"}


def installed(binary, env, cwd, *args, error=None, **extra):
    # The production Meo executable has no C++ table instrumentation.
    # Its matching instrumented control runs separately in main().
    p = subprocess.run([binary,*args],cwd=cwd,env=dict(env,**extra),
                       capture_output=True,text=True,timeout=420)
    require(p.returncode == int(error is not None) and (not error or error in p.stderr),
            (args,p.returncode,p.stderr[-500:]))
    require(not list(cwd.rglob(".stage-*")) and "resource release failed" not in p.stderr,
            (args,p.stderr[-500:]))
    return p.stdout.strip()


def execute(binary, env, cwd, *args, error=None, **extra):
    p = subprocess.run([binary, *args], cwd=cwd, env=dict(env, MEO_BIND_REPORT="1", **extra),
                       capture_output=True, text=True, timeout=420)
    require("meo-bind: live tables=0 children=0 directories=0" in p.stderr, (args, p.returncode, p.stderr[-400:]))
    require(p.returncode == int(error is not None) and (not error or error in p.stderr),
            (args, error, p.returncode, p.stderr[-1000:]))
    require(not list(cwd.rglob(".stage-*")), "leftover stage")
    return p.stdout.strip()


def reference(compiler, work, entry, report, choices, approved, image):
    # Independent interpreter of the same rules. Use the actual staged header
    # and compare every discovery, contract, declaration, mapping and output.
    module, header = entry.split("/")
    tool = Review(compiler, work)
    old = tool.generate(entry, symbols=list(choices["functions"]), version_file=module + "/VERSION")
    for key in sorted(set(report) | set(old)):
        if key not in ("tools", "inspection"):
            require(old[key] == report[key], (module, "inspection differs", key))
    expected = review_document(Review(compiler, work), old, dict(choices, inspection=old["inspection"]))
    require(approved["contracts"] == expected["contracts"], "contract mismatch")
    files, rows = render(module, header, old, expected["contracts"])
    for path, data in files.items():
        require((image / path).read_bytes() == data, path)
    require(json.loads((image.parent / "bindings.json").read_bytes()) == rows, "source mapping mismatch")
    return expected


def decision_fields(value):
    """Count supplied decision leaves, excluding generated inspection metadata."""
    if isinstance(value, dict):
        return sum(decision_fields(v) for v in value.values())
    if isinstance(value, list):
        return sum(decision_fields(v) for v in value)
    return 1


def control(compiler, binary, env, work, executor=execute, project_run=run):
    p = Project(compiler, work, "meter", "meter.h", "meter.c",
                "module meter;\npublic int64 verify() { unsafe { return answer(); } }\n")
    put(p.pkg / "VERSION", "1\n")
    put(p.pkg / "meter.h", "int answer(void);\n#define BIAS 42\n")
    put(p.pkg / "meter.c", '#include "meter.h"\nint answer(void) { return BIAS; }\n')

    def author(*args, **kw):
        return executor(binary, env, work, *args, **kw)

    author("inspect", p.entry, p.report, "--provider-version-file", "meter/VERSION",
           "--constants", "BIAS", "--symbols", "answer")
    report = json.loads(p.report.read_bytes())
    require(report["declarations"]["answer"].startswith("// meter/meter.h:1:5"), "source span")
    author("verify-constants", p.entry, p.report, "--assertions", "checks.h")
    author("generate-support", "support.h", "--slots", "2", "--prefix", "control")
    functions = dict(answer=binding(VALUE))
    choices = dict(schema=1, inspection=report["inspection"], functions=functions, rules={})
    print("Control decision fields", decision_fields(functions), flush=True)
    author("draft", p.report, p.author, error="allocation failed", MEO_BIND_FAIL_ALLOCATION="1")
    author("draft", p.report, p.author, error="interrupted", MEO_BIND_INTERRUPT_PUBLICATION="1")
    require(not p.author.exists(), "partial draft")
    author("draft", p.report, p.author)
    author("draft", p.report, p.author, error="new output")
    draft = json.loads(p.author.read_bytes())
    require(draft == draft_decisions(report), draft)
    author("review", p.report, p.approved, "--decisions", p.author, error="error or transfer predicate")
    require(not p.approved.exists(), "draft published")
    draft["functions"]["answer"]["call"] = functions["answer"]["call"]
    require(draft == choices, draft)
    put(p.author, json.dumps(draft))
    review = ("review", p.report, p.approved, "--decisions", p.author)
    author(*review)
    before = p.approved.read_bytes()
    for invalid, reason in [(dict(choices, schema=2), "schema"), (dict(choices, inspection="old"), "inspection")]:
        put(p.author, json.dumps(invalid))
        author(*review, error=reason)
        require(p.approved.read_bytes() == before, "rejected review published")
    put(p.author, json.dumps(choices))
    author("generate", p.entry, "answer.meo", "--review", p.approved)
    publish = ("generate-package", p.entry, p.out, "--review", p.approved)
    author(*publish)
    old = tree(p.out)
    author(*publish, error="allocation failed", MEO_BIND_FAIL_ALLOCATION="1")
    require(tree(p.out) == old, "allocation failure changed publication")
    author(*publish, error="interrupted", MEO_BIND_INTERRUPT_PUBLICATION="1")
    require(tree(p.out) == old, "interrupted publication")
    changed = json.loads(before)
    changed["report"]["tools"]["meo-bind"] = "changed"
    put(work / "changed.json", json.dumps(changed))
    delta = json.loads(author("review-diff", p.approved, "changed.json"))
    require(delta["changed_context"] == ["tools"] and delta["affected"] == ["answer"], delta)
    author(*publish[:-1], "changed.json", error="tools")
    require(tree(p.out) == old, "stale review published")
    author(*publish)
    directory = p.out / json.loads((p.out / "current.json").read_bytes())["image"]
    shutil.copytree(directory / "meter", work / "client/meter")
    client = work / "client"
    project_run(compiler, "create", "cli", "reader", cwd=client, env=env)
    app = client / "reader"
    manifest = app / "meo.toml"
    put(manifest, manifest.read_text() + '\n[dependencies]\nmeter={path="../meter"}\n')
    put(app / "src/reader/main.meo", 'module reader;\nimport meter as pkg;\n'
        'import std.console { print };\nvoid main() { print(pkg.verify()); }\n')
    project_run(compiler, "update", cwd=app, env=env)
    for action in ("pin", "verify", "build", "stage"):
        author("--root", client, action, "reader", "pin.json", *(["staged"] if action == "stage" else []))
    require(project_run(compiler, "run", cwd=app, env=env) == "42", "real consumer")
    stage = work / "staged"
    pointer = json.loads((stage / "current.json").read_bytes())
    require(project_run(stage / pointer["image"] / pointer["program"], cwd=stage, env=env) == "42", "staged consumer")
    put(client / "meter/meter.c", "#error changed\n")
    author("--root", client, "verify", "reader", "pin.json", error="meter.c")
    print("PASS installed author commands, review invalidation, interruption and staged consumer", flush=True)


def sample(compiler, binary, env, work, inputs, name, baseline, *, queue_probe=None):
    work.mkdir()
    source = work / "source"
    start = time.monotonic()
    entry = execute(binary, env, work, "sample", name, inputs / SAMPLES[name], source)
    prepare_ms = round((time.monotonic()-start)*1000)
    approved = None
    for place in (source, work / "relocated author"):
        if place != source:
            source.rename(place)
        start = time.monotonic()
        if place == source:
            execute(binary, env, place, "draft", "inspect.json", "draft.json")
            draft = json.loads((place / "draft.json").read_bytes())
            require(draft == draft_decisions(json.loads((place / "inspect.json").read_bytes())), name)
        execute(binary, env, place, "review", "inspect.json", "approved.json", "--decisions", "decisions.json")
        execute(binary, env, place, "generate-package", entry, "published", "--review", "approved.json")
        generate_ms = round((time.monotonic()-start)*1000)
        out = place / "published"
        image = out / json.loads((out / "current.json").read_bytes())["image"] / name
        current = json.loads((place / "approved.json").read_bytes())
        if approved:
            require(approved == current and previous == tree(image.parent), "relocation difference")
        else:
            previous = tree(image.parent)
            approved = current
    report, choices = approved["report"], approved["decisions"]
    oracle = reference(compiler, place, entry, report, choices, approved, image)
    put(place / "old.json", json.dumps(oracle))
    prior = tree(out)
    execute(binary, env, place, "generate-package", entry, "published", "--review", "old.json", error="tools")
    require(tree(out) == prior, "accepted stale tool")
    if baseline:
        with zipfile.ZipFile(baseline / (name + ".zip")) as original:
            for f in previous:
                require((image.parent / f).read_bytes() == original.read(f), f)
    from types import SimpleNamespace
    p = SimpleNamespace(root=place, compiler=compiler, module=name, pkg=place / name)
    p.approved, p.author = place / "approved.json", place / "decisions.json"
    archive = work / "consumer.zip"
    receipt = bundle(p, image, report, env, archive)
    metrics, _ = consume(compiler, work / "extracted", archive, receipt, env, False)
    def matched(a, b):
        if isinstance(a, dict) and isinstance(b, dict):
            return sum(matched(v, b.get(k)) for k, v in a.items())
        if isinstance(a, list) and isinstance(b, list):
            return sum(matched(x, y) for x, y in zip(a, b))
        return int(a != "?" and isinstance(a, str) and a == b)
    metrics.update(prefilled=matched(draft["functions"], choices["functions"]), sample_ms=prepare_ms, review_generate_ms=generate_ms, decisions=len(choices["functions"]),
                   decision_fields=decision_fields(choices["functions"]) + decision_fields(choices["rules"]),
                   image_bytes=sum(f.stat().st_size for f in image.parent.rglob("*") if f.is_file()))
    if name == "widgets":
        from tests.interop.events.native_event_queue_tests import queued_consumer, HERE
        from tests.interop.bindings.native_generation_tests import ROOT
        host = {"win32": "windows", "linux": "linux", "darwin": "macos"}[sys.platform]
        baseline = json.loads((ROOT / "tests/baselines/native/publication.json").read_bytes())
        api = (p.pkg / "src/widgets/api.meo").read_text()
        queue = Project(compiler, work / "queue", name, "tree.h", "provider.c", api + (HERE / "burst.meo").read_text())
        for filename in ("tree.h", "tree.a", "meo.toml", "VERSION"):
            shutil.copyfile(p.pkg / filename, queue.pkg / filename)
        queue_env = dict(env, MEO_TEST_AUTHOR=str(queue_probe or binary),
                         MEO_TEST_LEDGER="probe" if queue_probe else "reference")
        with patch.dict(os.environ, queue_env, clear=True):
            metrics["queue"] = queued_consumer(compiler, queue, choices["functions"],
                                              baseline["hosts"][host][name]["rgb_sha256"])
    print("PASS", name, metrics, flush=True)
    return metrics


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--inputs", required=True, type=Path)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--sample", choices=["all", "control", *SAMPLES], default="all")
    parser.add_argument("--reference", action="store_true", help="test an installed C++ reference")
    parser.add_argument("--reuse-install", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    os.environ.pop("MEO_TEST_AUTHOR", None)
    with tempfile.TemporaryDirectory(prefix="meo168 ") as folder:
        work = Path(folder).resolve()
        compiler = args.compiler.resolve()
        if not args.reuse_install:
            compiler = create_install(compiler, work)
        binary = compiler.with_name("meo-bind" + compiler.suffix)
        env = isolated(work)
        data = dict(author_bytes=binary.stat().st_size)
        probe = None
        if not args.reference:
            from tests.interop.bindings.native_bind_matrix import tracked_author
            probe = tracked_author(compiler,work,validate=False)
            def tracked(exe,environment,cwd,*args,error=None,**extra):
                import re
                result = subprocess.run([exe,"--compiler",compiler,*args],cwd=cwd,env=dict(environment,**extra),
                                        capture_output=True,text=True,timeout=420)
                require(re.search(r"peak \d+ final 0\nallocation attempts \d+\n\Z", result.stderr),
                        (args,result.stderr[-500:]))
                require(result.returncode == int(error is not None) and (not error or error in result.stderr),
                        (args,result.returncode,result.stderr[-500:]))
                require(not list(cwd.rglob(".stage-*")),args)
                return result.stdout.strip()
            control(compiler,probe,env,work/"tracked-control",executor=tracked)
        if args.sample in ("control", "all"):
            control(compiler, binary, env, work / "command",executor=execute if args.reference else installed)
        for name in SAMPLES:
            if args.sample in (name, "all"):
                with patch.object(sys.modules[__name__],"execute",execute if args.reference else installed):
                    data[name] = sample(compiler,binary,env,work/name,args.inputs.resolve(),name,args.baseline,
                                        queue_probe=probe)
    require(not work.exists(), "test workspace leaked")
    if args.report:
        put(args.report, json.dumps(data, indent=2, sort_keys=True) + "\n")
    print("PASS no Python in PATH, no source checkout required", flush=True)


if __name__ == "__main__":
    main()
