"""Disposable controls for command selection, evidence and asset checks."""
import contextlib
import io
import json
import re
from pathlib import Path
import sys
import tempfile
import unittest

from check_inventory import imported_inputs, manifest_inputs, reconcile, trace, validate, verify_wrappers, verify_routes
from support.runner import ROOT, execute, load_entries, main, select


class Runner(unittest.TestCase):
    def setUp(self):
        self.entries = load_entries()

    def test_selection(self):
        ids = [e["id"] for e in select(self.entries, ["quick"])]
        self.assertEqual(ids, [e["id"] for e in self.entries if e["tier"] == "quick"])
        self.assertEqual([e["id"] for e in select(self.entries, ["language", "ownership"],
                                                  ids=["phase36", "phase36"])], ["phase36"])
        for words in (["missing"], ["manual"], ["quick", "missing"]):
            with self.assertRaises(ValueError):
                select(self.entries, words)
        with self.assertRaises(ValueError):
            select(self.entries, [], ids=["missing"])
        with contextlib.redirect_stderr(io.StringIO()):
            for key in ("native-practical-baseline", "phase28b", "phase24-services", "navigation-review"):
                with self.assertRaises(SystemExit):
                    main(["--id", key])

    def test_probe_dependency(self):
        with self.assertRaisesRegex(ValueError, "context-leaks"):
            select(self.entries, [], ids=["effect-diagnostics"])
        ids = [e["id"] for e in select(self.entries, [], ids=["resolved-program", "context-leaks"])]
        self.assertEqual(ids, ["context-leaks", "resolved-program"])

    def test_inventory(self):
        row = next(entry for entry in self.entries if entry["tier"] == "quick")
        with self.assertRaises(ValueError):
            validate([row, row], ROOT)
        for change in [dict(command=["tests/no-such-script.py"]),
                       dict(command=["{bad_option}"]), dict(topics=["missing"]),
                       dict(command=["--stress"]), dict(command=["--loopback"]),
                       dict(gate="historical")]:
            with self.assertRaises(ValueError):
                validate([dict(row, **change)], ROOT)
        reconcile({"case.meo": ["parent"]}, {})
        for assets, decisions in [({"orphan": []}, {}), ({}, {"stale": "gone"})]:
            with self.assertRaises(ValueError):
                reconcile(assets, decisions)

    def test_evidence(self):
        with tempfile.TemporaryDirectory(prefix="runner with spaces ") as tmp:
            root = Path(tmp)
            flag = root / "should not run"
            values = dict(python=sys.executable, scratch=str(root / "scratch"), flag=str(flag))
            def job(key, code):
                return dict(self.entries[0], id=key, targets=["Windows", "Linux", "macOS"],
                            command=["{python}", "-c", code, "{flag}"])
            jobs = [job("first", "import os,sys;print(os.getcwd(),sys.argv[1]);sys.exit(7)"),
                    job("later", "import pathlib,sys;pathlib.Path(sys.argv[1]).touch()")]
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                self.assertEqual(execute(jobs, values, root), 7)
            self.assertFalse(flag.exists())
            report = json.loads((root / "results.json").read_text(encoding="utf8"))
            self.assertEqual(report["later"]["status"], "unrun")
            first = json.loads((root / "first-failure.log").read_text(encoding="utf8"))
            self.assertEqual(first["stdout"].strip(), f"{ROOT} {flag}")

            for stream in ("stdout", "stderr"):
                alarm = job("alarm", f"import sys; print('ALARM', file=sys.{stream})")
                with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()):
                    self.assertEqual(execute([alarm, jobs[1]], values, root), 1)
                self.assertFalse(flag.exists())
                evidence = json.loads((root / "first-failure.log").read_text(encoding="utf8"))
                self.assertEqual(evidence[stream].strip(), "ALARM")

    def test_runtime_output(self):
        original = sys.path[:]
        sys.path.append(str(ROOT))
        try:
            from tests.runtime.cases.run_runtime_cases import audit_allocations
        finally:
            sys.path[:] = original

        def probe(*args):
            return 0, "ok\nallocation attempts 1" if args == ("count",) else "ok"

        with contextlib.redirect_stdout(io.StringIO()):
            audit_allocations("control", probe, "ok")
        with self.assertRaisesRegex(RuntimeError, "Could not measure control"):
            audit_allocations("control", probe, "wrong")

    def test_feature_paths(self):
        with tempfile.TemporaryDirectory(prefix="feature paths ") as tmp:
            root = Path(tmp)
            tests = root / "tests"
            support = tests / "support"
            support.mkdir(parents=True)
            for topic in ("records", "classes"):
                folder = tests / topic
                folder.mkdir()
                (folder / "provider.h").touch()
            programs = [tests / name / "program.py" for name in ("records", "classes")]
            for program in programs:
                program.write_text("print('test input')")
            imports = imported_inputs(root, "from tests.classes import program",
                                      "suite.py", {"program.py": programs})
            self.assertEqual(list(imports), [programs[1]])
            catalog = support / "inputs.json"
            catalog.write_text('{"provider.h":"records/provider.h"}')
            verify_routes(root)
            catalog.write_text('{"provider.h":"Records/provider.h"}')
            with self.assertRaisesRegex(ValueError, "misnamed input"):
                verify_routes(root)
            catalog.write_text('{"provider.h":"records/provider.h"}')
            (tests / "records/provider.h").unlink()
            with self.assertRaisesRegex(ValueError, "missing or misnamed"):
                verify_routes(root)
            catalog.write_text("{}")
            probe = tests / "classes/probe.c"
            probe.write_text('#include "../records/provider.h"')
            with self.assertRaisesRegex(ValueError, "missing relative include"):
                verify_routes(root)
            (tests / "records/provider.h").touch()
            verify_routes(root)
            workflow = root / ".github/workflows/build.yml"
            workflow.parent.mkdir(parents=True)
            workflow.write_text("run: python tests/classes/missing.py")
            with self.assertRaisesRegex(ValueError, "stale workflow"):
                verify_routes(root)
            (support / "phase54.py").touch()
            with self.assertRaisesRegex(ValueError, "phase-named"):
                verify_wrappers(tests)
            (tests / "fixtures").mkdir()
            with self.assertRaisesRegex(ValueError, "retired test directory"):
                verify_wrappers(tests)

    def test_guide_routes(self):
        guide = (ROOT / "tests/README.md").read_text(encoding="utf8")
        for href in re.findall(r"\]\(([^)]+)\)", guide):
            self.assertTrue((ROOT / "tests" / href.split("#")[0]).exists(), href)
        rows = guide.split("| Bug |", 1)[1].split("\n\n", 1)[0].splitlines()[2:]
        self.assertEqual(len(rows), 6)
        for row in rows:
            key = row.split("|")[-2].strip()
            self.assertEqual([e["id"] for e in select(self.entries, [], ids=[key])], [key])

    def test_manifest_identity(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            runtime = root / "runtime/cases/runtime_cases.json"
            rejects = root / "language/diagnostics/rejection_cases.json"
            for path in (runtime, rejects):
                path.parent.mkdir(parents=True)
            case = {"Name": "first", "Sources": ["one/input.meo"]}
            runtime.write_text(json.dumps([case, dict(case, Name="FIRST")]))
            with self.assertRaisesRegex(ValueError, "duplicate runtime"):
                list(manifest_inputs(root))
            runtime.write_text(json.dumps([case]))
            rejects.write_text('{"rejections":{"bad":"first","bad":"second"}}')
            with self.assertRaisesRegex(ValueError, "duplicate manifest key"):
                list(manifest_inputs(root))
            rejects.write_text(json.dumps({"rejections": {"renamed": "reason"},
                                           "sources": {"old": "old.meo"}, "modules": {"app": "err"}}))
            with self.assertRaisesRegex(ValueError, "rejection IDs differ"):
                list(manifest_inputs(root))
            runtime.write_text(json.dumps([dict(case, Sources=["../outside.meo"])]))
            with self.assertRaisesRegex(ValueError, "portable source"):
                list(manifest_inputs(root))

    def test_missing_inputs(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            harness = root / "tests/runtime/cases"
            harness.mkdir(parents=True)
            (harness / "runtime_cases.json").write_text('[{"Name":"missing"}]')
            with self.assertRaisesRegex(ValueError, "missing fixture"):
                trace(root, [])
            (harness / "alias.py").write_text('"""Legacy entry point."""\n')
            with self.assertRaisesRegex(ValueError, "broken legacy wrapper"):
                verify_wrappers(root / "tests")
            with self.assertRaisesRegex(ValueError, "missing reviewed consumer"):
                reconcile({"input": []}, {"input": "Check tests/runtime/cases/gone.py"})
            with self.assertRaisesRegex(ValueError, "review can now be retired"):
                reconcile({"input": ["found"]}, {"input": "dynamic"})


if __name__ == "__main__":
    unittest.main()
