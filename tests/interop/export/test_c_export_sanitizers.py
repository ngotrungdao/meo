"""Process-free regressions for allocation-control result validation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import subprocess
import unittest

from tests.interop.export.run_c_export_sanitizers import missing_injection_diagnostic, validate_result


class AllocationControlResults(unittest.TestCase):
    def test_six_controls_require_clean_exact_sweep_diagnostic(self):
        for mode in ("shared", "standalone"):
            for sweep, name in enumerate(("greet", "two_buffers", "label_buffer"), 1):
                code = 15 + sweep
                diagnostic = missing_injection_diagnostic(name)
                reports = ("ERROR: AddressSanitizer: heap-use-after-free\n",
                           "probe.c:1: runtime error: signed integer overflow\n",
                           "SUMMARY: UndefinedBehaviorSanitizer: undefined-behavior\n",
                           "ERROR: LeakSanitizer: detected memory leaks\n")
                with self.subTest(mode=mode, sweep=name, case="clean control"):
                    result = subprocess.CompletedProcess([mode], code, "", diagnostic + "\n")
                    validate_result(result, expect=code, diagnostic=diagnostic)
                for text in ("", missing_injection_diagnostic("wrong") + "\n",
                             diagnostic + " extra\n", "prefix " + diagnostic + "\n",
                             *[diagnostic + "\n" + report for report in reports]):
                    for stream in ("stdout", "stderr"):
                        with self.subTest(mode=mode, sweep=name, text=text, stream=stream):
                            result = subprocess.CompletedProcess(
                                [mode], code, text if stream == "stdout" else "",
                                text if stream == "stderr" else "")
                            with self.assertRaises(RuntimeError):
                                validate_result(result, expect=code, diagnostic=diagnostic)
                for wrong_code in (0, 1, code + 1):
                    with self.subTest(mode=mode, sweep=name, code=wrong_code):
                        result = subprocess.CompletedProcess(
                            [mode], wrong_code, "", diagnostic + "\n")
                        with self.assertRaises(RuntimeError):
                            validate_result(result, expect=code, diagnostic=diagnostic)

    def test_success_still_rejects_sanitizers(self):
        validate_result(subprocess.CompletedProcess(["normal"], 0, "", ""))
        for marker in ("AddressSanitizer", "runtime error:",
                       "UndefinedBehaviorSanitizer", "LeakSanitizer"):
            for stream in ("stdout", "stderr"):
                for code in (0, 16):
                    with self.subTest(marker=marker, stream=stream, code=code):
                        result = subprocess.CompletedProcess(
                            ["normal"], code, marker if stream == "stdout" else "",
                            marker if stream == "stderr" else "")
                        with self.assertRaises(RuntimeError):
                            validate_result(result, expect=code)

    def test_diagnostic_must_be_a_line_in_one_stream(self):
        diagnostic = missing_injection_diagnostic("greet")
        for split in range(1, len(diagnostic)):
            with self.subTest(split=split):
                result = subprocess.CompletedProcess(
                    ["control"], 16, diagnostic[:split], diagnostic[split:] + "\n")
                with self.assertRaises(RuntimeError):
                    validate_result(result, expect=16, diagnostic=diagnostic)
        for stdout, stderr in (("unterminated", diagnostic + "\n"),
                               (diagnostic + "\n", "unterminated"),
                               ("", diagnostic), (diagnostic, "")):
            with self.subTest(stdout=stdout, stderr=stderr):
                validate_result(subprocess.CompletedProcess(["control"], 16, stdout, stderr),
                                expect=16, diagnostic=diagnostic)
        for stdout, stderr in ((diagnostic + " extra", "\n"),
                               ("prefix ", diagnostic + " extra\n"),
                               (diagnostic + " extra\n", diagnostic[:10])):
            with self.subTest(stdout=stdout, stderr=stderr):
                with self.assertRaises(RuntimeError):
                    validate_result(subprocess.CompletedProcess(["control"], 16, stdout, stderr),
                                    expect=16, diagnostic=diagnostic)

    def test_contains_must_not_mix_streams(self):
        with self.assertRaises(RuntimeError):
            validate_result(subprocess.CompletedProcess(["normal"], 0, "hel", "lo"),
                            contains="hello")

    def test_control_rejects_report_on_opposite_stream(self):
        diagnostic = missing_injection_diagnostic("greet")
        for marker in ("AddressSanitizer", "runtime error:",
                       "UndefinedBehaviorSanitizer", "LeakSanitizer"):
            for stdout, stderr in ((diagnostic + "\n", marker),
                                   (marker, diagnostic + "\n")):
                with self.subTest(marker=marker, stdout=stdout, stderr=stderr):
                    with self.assertRaises(RuntimeError):
                        validate_result(
                            subprocess.CompletedProcess(["control"], 16, stdout, stderr),
                            expect=16, diagnostic=diagnostic)


if __name__ == "__main__":
    unittest.main()
