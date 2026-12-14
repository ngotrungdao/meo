import importlib.util
from pathlib import Path
import tempfile
import unittest
from unittest import mock


SCRIPT = Path(__file__).resolve().parents[2] / "scripts" / "build_tinycc.py"
spec = importlib.util.spec_from_file_location("build_tinycc", SCRIPT)
build_tinycc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(build_tinycc)


class InstallDistributionTests(unittest.TestCase):
    def test_explicit_destination_cannot_replace_existing_directory(self):
        with tempfile.TemporaryDirectory() as directory:
            destination = Path(directory) / "existing"
            destination.mkdir()
            (destination / "keep").write_text("keep")
            with self.assertRaisesRegex(RuntimeError, "Refusing to replace"):
                build_tinycc.main(destination)
            self.assertEqual((destination / "keep").read_text(), "keep")

    def test_unix_requires_explicit_destination(self):
        with mock.patch.object(build_tinycc.platform, "system", return_value="Linux"):
            with self.assertRaisesRegex(RuntimeError, "separate --output"):
                build_tinycc.main()

    def test_explicit_install_does_not_replace_late_destination(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            destination = root / "destination"
            distribution = root / "distribution"
            destination.mkdir()
            distribution.mkdir()
            with self.assertRaisesRegex(RuntimeError, "Refusing to replace"):
                build_tinycc.install_distribution(distribution, destination, replace_existing=False)
            self.assertTrue(destination.is_dir())
            self.assertTrue(distribution.is_dir())

    def test_unix_configure_runs_in_source_directory(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, stage, destination = root / "source", root / "stage", root / "tiny"
            source.mkdir()
            installed = stage / "install" / destination.relative_to(destination.anchor)
            installed.mkdir(parents=True)
            (source / "COPYING").write_text("license")
            with mock.patch.object(build_tinycc.shutil, "which", return_value="make"), \
                 mock.patch.object(build_tinycc, "run") as run:
                build_tinycc.unix_build(source, stage, destination, "Linux")
            self.assertEqual(run.call_args_list[0],
                             mock.call(["./configure", f"--prefix={destination}"], source))

    def test_build_failure_preserves_existing_distribution(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            destination = root / "tiny"
            destination.mkdir()
            (destination / "old").write_text("old")
            mkdtemp = tempfile.mkdtemp

            def local_mkdtemp(*args, **kwargs):
                kwargs["dir"] = root
                return mkdtemp(*args, **kwargs)

            with mock.patch.object(build_tinycc, "ROOT", root), \
                 mock.patch.object(build_tinycc.platform, "system", return_value="Windows"), \
                 mock.patch.object(build_tinycc.shutil, "which", return_value="git"), \
                 mock.patch.object(build_tinycc.tempfile, "mkdtemp", side_effect=local_mkdtemp), \
                 mock.patch.object(build_tinycc, "run"), \
                 mock.patch("builtins.print"), \
                 mock.patch.object(build_tinycc, "windows_build", side_effect=RuntimeError("build failed")):
                with self.assertRaisesRegex(RuntimeError, "build failed"):
                    build_tinycc.main()

            self.assertEqual((destination / "old").read_text(), "old")
            self.assertFalse(any(root.glob(".tiny-stage-*")))

    def test_replaces_existing_distribution(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            destination = root / "tiny"
            destination.mkdir()
            (destination / "old").write_text("old")
            distribution = root / "distribution"
            distribution.mkdir()
            (distribution / "new").write_text("new")

            build_tinycc.install_distribution(distribution, destination)

            self.assertEqual((destination / "new").read_text(), "new")
            self.assertEqual(sorted(path.name for path in root.iterdir()), ["tiny"])

    def test_restores_existing_distribution_if_install_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            destination = root / "tiny"
            destination.mkdir()
            (destination / "old").write_text("old")
            distribution = root / "distribution"
            distribution.mkdir()
            rename = Path.rename

            def failing_rename(path, target):
                if path == distribution:
                    raise OSError("install failed")
                return rename(path, target)

            with mock.patch.object(Path, "rename", failing_rename):
                with self.assertRaisesRegex(OSError, "install failed"):
                    build_tinycc.install_distribution(distribution, destination)

            self.assertEqual((destination / "old").read_text(), "old")
            self.assertTrue(distribution.is_dir())

    def test_refuses_to_replace_git_checkout(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            destination = root / "tiny"
            destination.mkdir()
            (destination / ".git").mkdir()
            distribution = root / "distribution"
            distribution.mkdir()

            with self.assertRaisesRegex(RuntimeError, "Git repository"):
                build_tinycc.install_distribution(distribution, destination)
            self.assertTrue((destination / ".git").is_dir())
            self.assertTrue(distribution.is_dir())


if __name__ == "__main__":
    unittest.main()
