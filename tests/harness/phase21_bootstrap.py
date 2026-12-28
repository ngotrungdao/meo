"""Exercise isolated candidate builds and the final replacement boundary."""
import argparse
from contextlib import nullcontext
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "scripts"))
import build_bind as build
import release_archive as release


def exercise(compiler, root):
    target = root / ("meo-bind" + build.EXE)
    prior = b"previous author"
    original = Path.replace
    target.write_bytes(prior)

    def checked_replace(path, dest):
        if dest == target:
            raise PermissionError("replacement denied")
        return original(path, dest)

    for stage in ("build", "validation", "replacement", "success"):
        with patch.object(Path, "replace", checked_replace if stage == "replacement" else original):
            with patch.object(subprocess, "check_output", return_value=b"invalid") if stage == "validation" else nullcontext():
                try:
                    if stage == "build":
                        bad = root / "broken"
                        (bad / "src").mkdir(parents=True)
                        (bad / "meo.toml").write_text("invalid")
                        (bad / "meo.lock").write_bytes(b"")
                        build.build_candidate(target, compiler, source=bad)
                    else:
                        build.build_candidate(target, compiler)
                except (subprocess.CalledProcessError, ValueError, PermissionError) as error:
                    if type(error) != {"build": subprocess.CalledProcessError, "validation": ValueError,
                                       "replacement": PermissionError}.get(stage):
                        raise
                else:
                    if stage != "success":
                        raise AssertionError(stage)
        if (target.read_bytes() == prior) != (stage != "success") or list(root.glob(".bind-build-*")):
            raise AssertionError(stage)
    pin = release.file_digest(target)
    host = release.host()
    release.check_author_install(root, host, pin)
    for wrong in release.HOSTS:
        if wrong == host:
            continue
        with target.open("rb") as stream:
            try:
                release.verify_author(stream, wrong, pin)
            except RuntimeError as error:
                if "does not match" not in str(error):
                    raise
            else:
                raise AssertionError(wrong)
    try:
        release.check_author_install(root, host, "0"*64)
    except RuntimeError as error:
        if "digest differs" not in str(error):
            raise
    else:
        raise AssertionError("stale author")
    project = root / "consumer"
    subprocess.run([compiler, "create", "cli", project.name], cwd=root, check=True)
    target.rename(root / "unavailable")
    try:
        release.check_author_install(root, host, pin)
    except RuntimeError as error:
        if "missing" not in str(error):
            raise
    else:
        raise AssertionError("missing author")
    subprocess.run([compiler, "build"], cwd=project, check=True)
    subprocess.run([compiler, "run"], cwd=project, check=True)
    print("PASS isolated candidate build, build/validation/replacement rollback and consumer")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    with tempfile.TemporaryDirectory(prefix="author bootstrap ") as temp:
        exercise(parser.parse_args().compiler.resolve(), Path(temp).resolve())
