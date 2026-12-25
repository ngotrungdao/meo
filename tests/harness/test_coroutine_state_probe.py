"""Regressions for staging generated coroutine-state fixtures."""

import argparse
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import run_coroutine_state_probe as probe


class FatalEvidence(unittest.TestCase):
    def test_requires_fatal_suspended_state_and_peer_origin(self):
        stderr = ("fatal injection armed with task 0 suspended\n"
                  "MEO exception storage failed\n"
                  "suspended allocations at exit: 5\n"
                  "task 0 coroutine at exit: yields=1 completed=0 suspended=1\n"
                  "suspended task 0 origin allocations at exit: 3\n")
        result = subprocess.CompletedProcess([], 1, "", stderr)
        self.assertTrue(probe.fatal_evidence(result))
        for altered in (
                stderr.replace("origin allocations at exit: 3", "origin allocations at exit: 0"),
                stderr.replace("suspended=1", "suspended=0"),
                stderr.replace("suspended=1", "suspended=10"),
                stderr.replace("completed=0", "completed=1"),
                stderr.replace("suspended allocations at exit: 5", "suspended allocations at exit: 0"),
                stderr.replace("MEO exception storage failed", "other failure")):
            with self.subTest(stderr=altered):
                self.assertFalse(probe.fatal_evidence(
                    subprocess.CompletedProcess([], 1, "", altered)))
        self.assertFalse(probe.fatal_evidence(subprocess.CompletedProcess([], 0, "", stderr)))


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
            fixture = probe.FIXTURES / "coroutine_state.meo"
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
