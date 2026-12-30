"""Regressions for staging generated coroutine-state fixtures."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from tests.concurrency.coroutines import run_coroutine_state_probe as probe


class FatalEvidence(unittest.TestCase):
    def test_emergency_stop_requires_pre_injection_attribution(self):
        stderr = ("fatal injection armed with task 0 suspended\n"
                  "suspended task 0 origin allocations before injection: 3\n"
                  "MEO emergency stop: unprotected coroutine stack\n")

        def evidence(text, broken=False, code=125):
            return probe.containment_evidence(subprocess.CompletedProcess([], code, "", text), broken)

        self.assertTrue(evidence(stderr))
        self.assertFalse(evidence(stderr, broken=True))
        self.assertTrue(evidence(stderr.replace(": 3", ": 0"), broken=True))
        self.assertFalse(evidence(stderr, code=1))
        for altered in (stderr.replace(": 3", ": 0"), stderr.replace(": 3", ": 3x"),
                        stderr.replace("task 0 suspended", "task 1 suspended"),
                        stderr.replace("unprotected coroutine stack", "unrelated failure"),
                        stderr + "suspended allocations at exit: 5\n"):
            with self.subTest(stderr=altered):
                self.assertFalse(evidence(altered))


class FixtureStaging(unittest.TestCase):
    def test_program_is_copied_without_invoking_compiler(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            source = root / "input.c"
            source.write_bytes(b"fixture\r\n")
            stage = root / "stage"
            stage.mkdir()
            with patch.object(probe, "run") as run:
                program = probe.prepare_program(
                    argparse.Namespace(compiler=None, program=source), stage, {})
            run.assert_not_called()
            self.assertEqual(program, stage / "program.c")
            self.assertEqual(program.read_bytes(), source.read_bytes())
            program.write_bytes(b"changed")
            self.assertEqual(source.read_bytes(), b"fixture\r\n")

    def test_compiler_generates_fixture_and_errors_propagate(self):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            args = argparse.Namespace(compiler="compiler", program=None)
            env = {"EXAMPLE": "value"}
            with patch.object(probe.shutil, "which", return_value=None), \
                 patch.object(probe, "run", return_value=subprocess.CompletedProcess(
                     [], 0, "", "")) as run:
                self.assertEqual(probe.prepare_program(args, directory, env),
                                 directory / "program.c")
            fixture = probe.FIXTURES / "concurrency/coroutines/providers/coroutine_state.meo"
            run.assert_called_once_with(
                [Path("compiler").resolve(), "--emit-c", "--c-header",
                 fixture.with_suffix(".h"), fixture, directory / "program.c"], env)
            with patch.object(probe, "run", return_value=subprocess.CompletedProcess(
                    [], 1, "stdout", "stderr")):
                with self.assertRaisesRegex(RuntimeError, "fixture generation failed"):
                    probe.prepare_program(args, directory, env)

    def test_missing_program_does_not_create_output(self):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp)
            with self.assertRaises(FileNotFoundError):
                probe.prepare_program(
                    argparse.Namespace(compiler=None, program=directory / "missing"),
                    directory, {})
            self.assertFalse((directory / "program.c").exists())

    def test_argument_exclusivity(self):
        script = Path(probe.__file__)
        for args in (["--cc", "unused"],
                     ["--cc", "unused", "--compiler", "a", "--program", "b"],
                     ["--compiler", "a"], ["--cc", "unused", "--program"]):
            with self.subTest(args=args):
                result = subprocess.run([sys.executable, str(script), *args],
                                        capture_output=True, text=True)
                self.assertEqual(result.returncode, 2, result.stderr)
                self.assertIn("error:", result.stderr)

    def test_temporary_directory_removed_on_staging_failure(self):
        for option in ("--compiler", "--program"):
            with self.subTest(option=option):
                staged = []

                def fail(args, directory, env):
                    staged.append(directory)
                    (directory / "partial.c").write_text("partial")
                    raise RuntimeError("staging failed")

                with patch.object(sys, "argv", ["probe", "--cc", "unused", option, "input"]), \
                     patch.object(probe, "compiler_base", return_value=[]), \
                     patch.object(probe, "prepare_program", side_effect=fail):
                    with self.assertRaisesRegex(RuntimeError, "staging failed"):
                        probe.main()
                self.assertEqual(len(staged), 1)
                self.assertFalse(staged[0].exists())


if __name__ == "__main__":
    unittest.main()
