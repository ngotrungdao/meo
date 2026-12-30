from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import importlib.util
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock


SCRIPT = TESTS.parent / "scripts" / "generate_unicode_case.py"
spec = importlib.util.spec_from_file_location("generate_unicode_case", SCRIPT)
generator = importlib.util.module_from_spec(spec)
spec.loader.exec_module(generator)


class UnicodeGeneratorTests(unittest.TestCase):
    def test_command_writes_package_header(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            scripts = root / "scripts"
            runtime = root / "stdlib" / "text" / "native" / "unicode"
            data = root / "data"
            scripts.mkdir()
            runtime.mkdir(parents=True)
            data.mkdir()
            script = scripts / SCRIPT.name
            shutil.copy2(SCRIPT, script)
            (data / "UnicodeData.txt").write_text(
                "0041;LATIN CAPITAL LETTER A;Lu;0;L;;;;;N;;;;0061;\n", encoding="utf-8"
            )
            (data / "SpecialCasing.txt").write_text("", encoding="utf-8")
            (data / "CaseFolding.txt").write_text("0041; C; 0061;\n", encoding="utf-8")
            (data / "DerivedCoreProperties.txt").write_text("0041; Cased\n", encoding="utf-8")
            (data / "license.txt").write_text("Test fixture\n", encoding="utf-8")

            subprocess.run([sys.executable, "-B", str(script), str(data)], check=True)

            output = (runtime / "unicode_case_data.h").read_text(encoding="utf-8")
            self.assertIn("{0x41, 0x41, {0x61}, 1}", output)

    def test_generates_ranges_expansions_and_ignores_conditional_cases(self):
        with tempfile.TemporaryDirectory() as directory:
            data = Path(directory)
            (data / "UnicodeData.txt").write_text(
                "0041;A;Lu;0;L;;;;;N;;;;0061;\n"
                "0042;B;Lu;0;L;;;;;N;;;;0062;\n", encoding="utf-8"
            )
            (data / "SpecialCasing.txt").write_text(
                "00DF; 00DF; 0053 0073; 0053 0053; ;\n"
                "0041; 0062; 0041; 0041; tr;\n", encoding="utf-8"
            )
            (data / "CaseFolding.txt").write_text(
                "00DF; F; 0073 0073;\n0042; T; 0062;\n", encoding="utf-8"
            )
            (data / "DerivedCoreProperties.txt").write_text(
                "0041..005A; Cased\n0027; Case_Ignorable\n", encoding="utf-8"
            )
            (data / "license.txt").write_text('License "test"\\value\n', encoding="utf-8")

            output = generator.generate(data)

            self.assertIn("{0x41, 0x42, {0x61}, 1}", output)
            self.assertIn("{0xDF, 0xDF, {0x53, 0x53}, 2}", output)
            self.assertIn("{0xDF, 0xDF, {0x73, 0x73}, 2}", output)
            self.assertIn("{0x0041, 0x005A}", output)
            self.assertIn(r'License "test"\value', output)

    def test_rejects_mappings_longer_than_runtime_supports(self):
        with self.assertRaisesRegex(ValueError, "Unexpected mapping length"):
            generator.set_mapping({}, 65, "0061 0062 0063 0064")

    def test_missing_data_does_not_replace_existing_header(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            runtime = root / "stdlib" / "text" / "native" / "unicode"
            runtime.mkdir(parents=True)
            output = runtime / "unicode_case_data.h"
            output.write_text("existing", encoding="utf-8")
            with mock.patch.object(generator, "ROOT", root), \
                 mock.patch("sys.argv", ["generate_unicode_case.py", str(root / "missing")]):
                with self.assertRaises(FileNotFoundError):
                    generator.main()
            self.assertEqual(output.read_text(encoding="utf-8"), "existing")


if __name__ == "__main__":
    unittest.main()
