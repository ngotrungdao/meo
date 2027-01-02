"""Replay the frozen post-46 project audit and its reviewed corrections."""
import argparse
import json
from pathlib import Path
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT))
from tests.support.project import invoke, replace_once


def read(name):
    return json.loads((ROOT / "plans" / name).read_text(encoding="utf8"))


def run(root, compiler):
    plan = read("phase-47-cases.json")
    baseline = read(plan["baseline"])
    assert baseline["compilerInputs"] == plan["baselineCompilerInputs"]
    cases = {c["id"]: c for c in baseline["cases"]}
    assert len(cases) == len(baseline["cases"]) == 127
    groups = plan["rejectPreviouslyAccepted"]
    reject = [key for group in groups.values() for key in group]
    earlier = plan["remainRejectedEarlierGenericDiagnostic"]
    ids = reject + earlier + plan["preserveAccepted"]
    assert len(set(ids)) == len(ids) and len(reject) == 19
    for key in ids:
        assert cases[key]["checkExit"] == int(key in earlier)
    invoke(root, compiler, "create", "cli", "audit")
    app = root / "audit"
    src = app / "src/audit/main.meo"

    def check(source, status, message="", build=False):
        src.write_text(source, encoding="utf8")
        for args in [("check",)] + ([("build",), ("build", "--debug")] if build else []):
            p = invoke(app, compiler, *args, status=status)
            if status:
                assert "main.meo:" in p.stderr and message in p.stderr, (source, p.stderr)

    messages = {"deliveryProof": "before reading value",
                "receiveWrapperEligibility": "ReceiveResult",
                "setArgumentOwnership": "weak argument"}
    expected = {k: messages[g] for g, keys in groups.items() for k in keys}
    expected.update(dict.fromkeys(earlier, "ReceiveResult"))
    rejected = 0
    for key, case in cases.items():
        status = int(key in reject or case["checkExit"])
        rejected += status
        try:
            check(case["source"], status, expected.get(key, ""), key in expected)
        except Exception:
            print("Failed case", key, flush=True)
            raise
    assert rejected == 96
    for key in groups["setArgumentOwnership"]:
        source = cases[key]["source"]
        op = next(op for op in ("union", "intersection", "difference") if "." + op + "(" in source)
        for other in ("union", "intersection", "difference"):
            text = replace_once(source, "." + op + "(", "." + other + "(")
            check(text, 1, "weak argument")
            slot = "sets[0]" if "sets[0]" in text else "m[1]"
            check(replace_once(text, slot, "&" + slot), 0)

    copy = cases["rCopy"]["source"].rsplit("}", 1)[0]
    check(copy + "if (r.status == ChannelStatus.Received) { print(s.value); } }",
          1, "before reading value")
    check(copy + "if (s.status == ChannelStatus.Received) { print(s.value); } }", 0)
    check("module audit; class Box {} void main() { own Box n = new Box(); await n; }", 1, "Task<T> or Isolate<T>")
    for key in ("setGood", "setGuarded", "guarded", "recordGuard"):
        check(cases[key]["source"], 0, build=True)
        invoke(app, compiler, "run")
    for case in plan["additionalProjects"]:
        check(case["source"], case["checkExit"], build=True)
        assert invoke(app, compiler, "run").stdout.strip() == case["stdout"]
        for edit in case["rejectedEdits"]:
            check(replace_once(case["source"], edit["replace"], edit["with"]), 1, build=True)
    print("PASS 127 audit checks, 19 corrections and guarded Set project")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    with tempfile.TemporaryDirectory() as tmp:
        run(Path(tmp), parser.parse_args().compiler.resolve())
