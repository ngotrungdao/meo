"""Offline regression checks: no board, serial port, or firmware required."""

import contextlib
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import capture_serial as capture


class CaptureBehaviorTests(unittest.TestCase):
    def run_main(self, argv):
        output = io.StringIO()
        with contextlib.redirect_stdout(output):
            status = capture.main(argv)
        return status, output.getvalue()

    def test_exact_prefix_is_not_complete_even_with_zero_marker(self):
        for data in (capture.EXPECTED,
                     capture.EXPECTED.replace(b"\n", b"\r\n")):
            self.assertTrue(capture.classify(data).startswith("INCONCLUSIVE:"))

    def test_wrong_trailing_queued_bytes_cannot_make_prefix_pass(self):
        # A capture file may end at the marker while wrong bytes remain queued
        # in a driver. Neither that prefix nor the later-drained stream passes.
        self.assertTrue(capture.classify(capture.EXPECTED).startswith("INCONCLUSIVE:"))
        self.assertTrue(capture.classify(capture.EXPECTED + b"wrong").startswith("FAIL:"))

    def test_partial_bytes_preserved_and_reported(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "raw.bin"
            path.write_bytes(b"partial\x00\xff")
            status, output = self.run_main(["--input", str(path)])
            self.assertEqual(status, 2)
            self.assertIn("BYTES 9", output)
            self.assertIn(repr(b"partial\x00\xff"), output)
            self.assertIn("unconsumed", output)
            self.assertEqual(path.read_bytes(), b"partial\x00\xff")

    def test_empty_partial_and_marker_only_never_pass(self):
        for data in (b"", b"VO4_USB_TEST_BEGIN", b"partial"):
            self.assertTrue(capture.classify(data).startswith("INCONCLUSIVE:"))
        self.assertTrue(capture.classify(
            b"VO4_USB_ENTRY_RETURNED_ZERO\n").startswith("FAIL:"))
        self.assertTrue(capture.classify(
            b"VO4_USB_ENTRY_RETURNED_NONZERO: 37\n").startswith("FAIL:"))

    def test_synthetic_com_reassignment_cannot_open_either_device(self):
        # PnP first says COM8 is TARGET, then COM8 becomes OTHER. The safe
        # fallback must not enumerate or open either device at all.
        with mock.patch.object(subprocess, "run", side_effect=[
                ("COM8", "TARGET"), ("COM8", "OTHER")]) as lookup, \
                mock.patch.object(subprocess, "Popen") as spawn, \
                mock.patch("builtins.open") as opened:
            status, output = self.run_main([
                "--serial", "TARGET", "--output", "unused.bin",
                "--seconds", "10", "--wait-device", "60"])
        self.assertEqual(status, 3)
        self.assertIn("UNSUPPORTED", output)
        lookup.assert_not_called()
        spawn.assert_not_called()
        opened.assert_not_called()

    def test_legacy_worker_invocation_also_fails_closed(self):
        with mock.patch.object(subprocess, "Popen") as spawn, \
                mock.patch("builtins.open") as opened:
            status, output = self.run_main([
                "--worker", "--serial", "TARGET", "--output", "unused.bin"])
        self.assertEqual(status, 3)
        self.assertIn("no worker", output)
        spawn.assert_not_called()
        opened.assert_not_called()

    def test_supervisor_death_has_no_worker_or_driver_to_orphan(self):
        # Exercise an abrupt exit after the formerly supervised invocation.
        # Popen is forbidden inside that process; there is no job/child to reap.
        script = (
            "import os,sys,subprocess; from unittest import mock; "
            "sys.path.insert(0,sys.argv[1]); import capture_serial as c; "
            "p=mock.patch.object(subprocess,'Popen',"
            "side_effect=AssertionError('worker spawned')); p.start(); "
            "s=c.main(['--serial','TARGET','--output',sys.argv[2]]); "
            "sys.stdout.flush(); os._exit(s)"
        )
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "raw.bin"
            result = subprocess.run(
                [sys.executable, "-B", "-c", script,
                 str(Path(capture.__file__).parent), str(path)],
                capture_output=True, text=True, timeout=10)
            self.assertEqual(result.returncode, 3, result.stderr)
            self.assertIn("no worker", result.stdout)
            self.assertFalse(path.exists())

    def test_output_permission_failure_is_error_3_without_open(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "protected"
            path.mkdir()
            status, output = self.run_main([
                "--serial", "TARGET", "--output", str(path)])
            self.assertEqual(status, 3)
            self.assertNotIn("Traceback", output)
            self.assertTrue(path.is_dir())

    def test_input_permission_failure_is_error_3_not_traceback(self):
        with mock.patch.object(Path, "is_file", return_value=True), \
                mock.patch.object(Path, "read_bytes",
                               side_effect=PermissionError("access denied")):
            status, output = self.run_main(["--input", "protected.bin"])
        self.assertEqual(status, 3)
        self.assertIn("INSPECTION_ERROR", output)
        self.assertIn("access denied", output)
        self.assertNotIn("Traceback", output)

    def test_existing_output_not_overwritten(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "raw.bin"
            path.write_bytes(b"existing")
            status, _ = self.run_main([
                "--serial", "TARGET", "--output", str(path)])
            self.assertEqual(status, 3)
            self.assertEqual(path.read_bytes(), b"existing")

    def test_unreadable_input_is_error_3(self):
        with tempfile.TemporaryDirectory() as directory:
            status, output = self.run_main([
                "--input", str(Path(directory) / "missing.bin")])
        self.assertEqual(status, 3)
        self.assertIn("INSPECTION_ERROR", output)


if __name__ == "__main__":
    unittest.main()
