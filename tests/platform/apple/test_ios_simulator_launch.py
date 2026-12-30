#!/usr/bin/env python3
"""Test iOS Simulator console launch cleanup and diagnostics."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import importlib.util
import subprocess
import unittest
from unittest import mock


path = TESTS / "platform/apple/run_ios_simulator_tests.py"
spec = importlib.util.spec_from_file_location("ios_simulator_tests", path)
simulator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(simulator)


class FakeProcess:
    def __init__(self, output):
        self.output = output
        self.returncode = None
        self.killed = False

    def start(self, command, cwd, stdout, stderr):
        stdout.write(self.output)
        stdout.flush()
        return self

    def poll(self):
        return self.returncode

    def wait(self, timeout):
        self.returncode = 0
        return 0

    def kill(self):
        self.killed = True
        self.returncode = -9


class SimulatorLaunchTests(unittest.TestCase):
    def test_waits_for_output_and_terminates(self):
        process = FakeProcess(b"42\n7\n")
        with mock.patch.object(simulator.subprocess, "Popen", side_effect=process.start), \
             mock.patch.object(simulator.subprocess, "run",
                               return_value=subprocess.CompletedProcess([], 0, "", "")) as terminate:
            output = simulator.launch_with_console("device", "bundle", Path("."))
        self.assertEqual(output, "42\n7\n")
        terminate.assert_called_once()
        self.assertFalse(process.killed)

    def test_termination_failure_is_reported_and_launch_is_killed(self):
        process = FakeProcess(b"42\n7\n")
        with mock.patch.object(simulator.subprocess, "Popen", side_effect=process.start), \
             mock.patch.object(simulator.subprocess, "run",
                               return_value=subprocess.CompletedProcess([], 1, "", "terminate failed")):
            with self.assertRaisesRegex(RuntimeError, "terminate failed"):
                simulator.launch_with_console("device", "bundle", Path("."))
        self.assertTrue(process.killed)

    def test_missing_lifecycle_output_times_out_and_terminates(self):
        process = FakeProcess(b"42\n")
        with mock.patch.object(simulator.subprocess, "Popen", side_effect=process.start), \
             mock.patch.object(simulator.subprocess, "run",
                               return_value=subprocess.CompletedProcess([], 0, "", "")) as terminate, \
             mock.patch.object(simulator.time, "monotonic", side_effect=[0, 121]):
            with self.assertRaisesRegex(RuntimeError, "timed out waiting for lifecycle output"):
                simulator.launch_with_console("device", "bundle", Path("."))
        terminate.assert_called_once()


if __name__ == "__main__":
    unittest.main()
