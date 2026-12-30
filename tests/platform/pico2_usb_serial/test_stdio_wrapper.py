"""Exercise the actual Pico wrapper on the host, without an SDK or board."""

import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock


ROOT = Path(__file__).resolve().parents[3]
WRAPPER = Path(__file__).with_name("stdio_wrapper.c")

if not __package__:
    sys.path.append(str(ROOT))
from tests.support.test_support import build_windows_executable


HEADER = """\
#include <stdbool.h>
bool stdio_init_all(void);
"""

STUBS = """\
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *scenario(void) {
    const char *value = getenv("MEO_WRAPPER_SCENARIO");
    return value ? value : "";
}

bool stdio_init_all(void) {
    return strcmp(scenario(), "init_failure") != 0;
}

int meo_generated_main(void) {
    if (strcmp(scenario(), "fixture") == 0) {
        puts("true\\ntrue\\n2\\ntrue\\n3\\n0");
        return 0;
    }
    if (strcmp(scenario(), "wrong_output") == 0) {
        puts("wrong fixture output");
        return 0;
    }
    puts("generated entrypoint returned an error");
    return 37;
}
"""

PREFIX = (
    "MEO_USB_TEST_BEGIN: weak_cleanup regression fixture\n"
    "Expected Meo output:\n"
)


def build_host_wrapper(executable, stub, root, windows):
    bundled = ROOT / "dist" / "meo.exe"
    bundled_clang = ROOT / "dist" / "llvm" / "bin" / "clang.exe"
    compiler = os.environ.get("CC")
    if compiler:
        # CC is one executable, not a shell command. Resolve relative paths
        # before changing the compiler's working directory to the temp dir.
        if "/" in compiler or "\\" in compiler:
            compiler = str(Path(compiler).resolve())
        resolved = shutil.which(compiler) or compiler
        use_bundled = windows and Path(resolved).resolve() == bundled_clang.resolve()
    else:
        use_bundled = windows and bundled_clang.is_file()
        if not use_bundled:
            compiler = next(
                (path for name in ("cc", "gcc", "clang") if (path := shutil.which(name))),
                None,
            )
            if not compiler:
                raise unittest.SkipTest("a host C compiler is required")

    if use_bundled:
        build_windows_executable(bundled, executable, [WRAPPER, stub], root,
                                 include_dirs=[root])
    else:
        try:
            subprocess.run([compiler, "-std=c99", "-I", str(root), str(WRAPPER),
                            str(stub), "-o", str(executable)],
                           cwd=root, check=True, capture_output=True, text=True,
                           timeout=120)
        except OSError as error:
            raise RuntimeError(f"Could not run host C compiler {compiler!r}: {error}") from error


class StdioWrapperBehaviorTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory(prefix="meo-pico-wrapper-")
        cls.addClassCleanup(cls.temp.cleanup)
        root = Path(cls.temp.name)
        (root / "pico").mkdir()
        (root / "pico" / "stdlib.h").write_text(HEADER, encoding="utf-8")
        stub = root / "stubs.c"
        stub.write_text(STUBS, encoding="utf-8")
        cls.executable = root / ("wrapper.exe" if os.name == "nt" else "wrapper")
        build_host_wrapper(cls.executable, stub, root, os.name == "nt")

    def run_wrapper(self, scenario):
        env = dict(os.environ, MEO_WRAPPER_SCENARIO=scenario)
        # Host main returns normally; we do not emulate the Pico SDK's _exit loop.
        # A timeout also makes an accidental loop in the wrapper a test failure.
        return subprocess.run([str(self.executable)], env=env, capture_output=True,
                              text=True, encoding="utf-8", timeout=10)

    def assert_result(self, scenario, status, stdout):
        result = self.run_wrapper(scenario)
        self.assertEqual(result.returncode, status, result.stderr)
        self.assertEqual(result.stdout, stdout)
        self.assertEqual(result.stderr, "")

    def test_stdio_init_failure_does_not_call_entrypoint(self):
        self.assert_result("init_failure", 2, "")

    def test_fixture_output_and_zero_return(self):
        self.assert_result("fixture", 0, PREFIX + "true\ntrue\n2\ntrue\n3\n0\n"
                           "MEO_USB_ENTRY_RETURNED_ZERO\n")

    def test_wrong_output_and_zero_return_are_not_classified_as_success(self):
        self.assert_result("wrong_output", 0, PREFIX + "wrong fixture output\n"
                           "MEO_USB_ENTRY_RETURNED_ZERO\n")

    def test_nonzero_return(self):
        self.assert_result("nonzero", 1, PREFIX + "generated entrypoint returned an error\n"
                           "MEO_USB_ENTRY_RETURNED_NONZERO: 37\n")


class HostCompilerSelectionTests(unittest.TestCase):
    def test_explicit_compiler_precedes_windows_bundle(self):
        compiler = str(ROOT / "compiler with spaces" / "clang.exe")
        with mock.patch.dict(os.environ, {"CC": compiler}), \
                mock.patch.object(Path, "is_file", return_value=True), \
                mock.patch("shutil.which", return_value=None), \
                mock.patch("subprocess.run") as run, \
                mock.patch(__name__ + ".build_windows_executable") as bundled:
            build_host_wrapper(Path("wrapper.exe"), Path("stubs.c"), ROOT, True)
        self.assertEqual(run.call_args.args[0][0], compiler)
        bundled.assert_not_called()

    def test_missing_explicit_compiler_fails_without_fallback(self):
        with mock.patch.dict(os.environ, {"CC": "missing-compiler.exe"}), \
                mock.patch.object(Path, "is_file", return_value=True), \
                mock.patch("shutil.which", return_value=None), \
                mock.patch("subprocess.run", side_effect=FileNotFoundError), \
                mock.patch(__name__ + ".build_windows_executable") as bundled:
            with self.assertRaisesRegex(RuntimeError, "missing-compiler.exe"):
                build_host_wrapper(Path("wrapper.exe"), Path("stubs.c"), ROOT, True)
        bundled.assert_not_called()

    def test_explicit_compiler_failure_does_not_fall_back(self):
        error = subprocess.CalledProcessError(1, ["broken-compiler"])
        with mock.patch.dict(os.environ, {"CC": "broken-compiler"}), \
                mock.patch("shutil.which", return_value=None), \
                mock.patch("subprocess.run", side_effect=error), \
                mock.patch(__name__ + ".build_windows_executable") as bundled:
            with self.assertRaises(subprocess.CalledProcessError):
                build_host_wrapper(Path("wrapper.exe"), Path("stubs.c"), ROOT, True)
        bundled.assert_not_called()

    def test_explicit_bundled_clang_uses_bundle_configuration(self):
        clang = ROOT / "dist" / "llvm" / "bin" / "clang.exe"
        with mock.patch.dict(os.environ, {"CC": str(clang)}), \
                mock.patch(__name__ + ".build_windows_executable") as bundled, \
                mock.patch("subprocess.run") as run:
            build_host_wrapper(Path("wrapper.exe"), Path("stubs.c"), ROOT, True)
        bundled.assert_called_once()
        run.assert_not_called()

    def test_unset_cc_uses_windows_bundle(self):
        with mock.patch.dict(os.environ), \
                mock.patch.object(Path, "is_file", return_value=True), \
                mock.patch(__name__ + ".build_windows_executable") as bundled, \
                mock.patch("subprocess.run") as run:
            os.environ.pop("CC", None)
            build_host_wrapper(Path("wrapper.exe"), Path("stubs.c"), ROOT, True)
        bundled.assert_called_once()
        run.assert_not_called()


if __name__ == "__main__":
    unittest.main()
