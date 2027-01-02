"""Profile a disposable Meo build separately from phase21_metrics release timings."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
from collections import defaultdict
import json
import statistics
import subprocess
import tempfile
import time
from types import SimpleNamespace

from tests.interop.events.native_event_queue_tests import compile_probe
from tests.interop.author.bind_candidate import ROOT, flat_source


def instrument():
    source = flat_source()
    # Only the test build has checkpoints or the controlled header mutation.
    for token, label in [
        ("this.clangValue = clangIdentity", "hash"),
        ('query.add("--version")', "target"),
        ("string pathValue = inRoot(toolOwner.rootValue, toolOwner.rootValue, entryValue)", "setup"),
        ("bool combined = workValue", "macros+deps"),
        ("checkDependencies(toolOwner, dir, beforeValue)", "validate"),
        ("weak json.Node nodesView = field(astOwner", "walk"),
        ('string afterFile = "";', "probe+deps"),
        ("own List<embed Option> apiOwner = new List<embed Option>();\n    List<embed Option> declsOwner", "classify"),
        ('string afterValue = "";\n    if (afterFile', "revalidate"),
        ('temp.clear();\n    putText(cmd?.argsChild?.[1]', "publish"),
    ]:
        assert source.count(token) == 1, token
        source = source.replace(token, f'console.writeError("@{label}\\n");\n    ' + token)
    source = source.replace("own json.Document astOwner = new json.Document(cToolUsing",
                            'console.writeError("@clang-ast\\n");\n    string meter = cToolUsing')
    source = source.replace('flagsAst, ""), outputLimit',
                            'flagsAst, "");\n    console.writeError("@parse\\n");\n'
                            '    own json.Document astOwner = new json.Document(meter, outputLimit')
    return source.replace('string afterFile = "";', '''
    if (entryValue == "mutate.h") { putText("leaf.h", "int answer(void); // changed\\n", false); }
    if (entryValue == "expand.h") { putText("leaf.h", "#include \\"more.h\\"\\nint answer(void);\\n", false); }
    string afterFile = "";''')


def check(compiler, reference, root, sanitize):
    subprocess.run([compiler, "create", "cli", "consumer"], cwd=root, check=True)
    project = root / "consumer"
    for action in ("build", "run"):
        subprocess.run([compiler, action], cwd=project, check=True)
    (root / "author.meo").write_bytes(instrument().encode())
    subprocess.run([compiler, "--emit-c", "author.meo", "program.c"], cwd=root, check=True)
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "meter",
                               ROOT / "tests/memory/allocations/providers/allocation_probe.c", compiler.parent / "stdlib",
                               sanitize, "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES",
                               "-DMEO_COUNT_ATTEMPTS", "-DMEO_TRACK_REALLOC", "-DMEO_AST_PROFILE",
                               "-DPROCESS_ARGUMENT_PROBE", "-DMEO_AUTHOR_PROBE")
    report = project / "report.json"
    leaf = project / "leaf.h"
    (project / "more.h").write_bytes(b"/* dependency */\n")
    (project / "meter.h").write_bytes(b"int answer(void);\n")
    args = ["--compiler", compiler, "inspect", "meter.h", report.name, "--symbols", "answer"]
    subprocess.run([reference, *args], cwd=project, check=True)
    expected = report.read_bytes()
    samples = defaultdict(list)
    for i, name in enumerate(["meter.h"] * 6 + ["mutate.h", "expand.h", "nested.h", "plain.h"]):
        args[3] = name
        if name != "meter.h":
            leaf.write_bytes(b"int answer(void);\n")
            (project / name).write_bytes(b'#include "leaf.h"\n')
        if name == "plain.h":
            # Neither a requested macro nor a type probe. Exercise both
            # standalone dependency scans as well as paths with spaces.
            (project / "empty leaf.h").write_bytes(b"/* empty */\n")
            (project / name).write_bytes(b'#include "empty leaf.h"\n')
            args = args[:5]
        report.write_bytes(b"previous")
        stage = "startup"
        start = time.perf_counter_ns()
        log = bytearray()
        with subprocess.Popen([probe, *args], cwd=project, env=env, stderr=subprocess.PIPE) as child:
            for line in child.stderr:
                log.extend(line)
                if line.startswith(b"@"):
                    now = time.perf_counter_ns()
                    if 0 < i < 6:
                        samples[stage].append((now - start) / 1e6)
                    start, stage = now, line.strip()[1:].decode()
            code = child.wait()
        if 0 < i < 6:
            samples[stage].append((time.perf_counter_ns() - start) / 1e6)
        assert b"final 0" in log and b"Sanitizer" not in log and b"runtime error:" not in log, log
        assert not list(project.glob(".stage-*"))
        if name in ("mutate.h", "expand.h"):
            assert code == 1 and b"changed during validation" in log and report.read_bytes() == b"previous", log
            assert (b"dependencies changed" in log) == (name == "expand.h"), log
        else:
            assert code == 0, log
            if name == "meter.h":
                assert report.read_bytes() == expected
            else:
                inputs = json.loads(report.read_bytes())["inputs"]
                assert ("empty leaf.h" if name == "plain.h" else "leaf.h") in inputs, inputs
    assert len(samples) == 13, samples.keys()
    print("Tracked stage medians (ms)", {k: round(statistics.median(v), 3) for k, v in samples.items()})
    print("PASS dependency changes, rollback, cleanup and tracked final 0")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--reference", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    options = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="inspect stages ") as tmp:
        check(options.compiler.resolve(), options.reference.resolve(), Path(tmp).resolve(), options.sanitize)
