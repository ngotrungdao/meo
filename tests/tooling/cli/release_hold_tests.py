"""Verify the local-only 0.1.0 publication hold and shipped checksum inventory."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import hashlib
import json
import re
import zipfile


ROOT = TESTS.parent


def require(ok, message):
    if not ok:
        raise ValueError(message)


def check_workflow(text):
    # The current workflow has one publish job, after the build/test jobs.
    before, marker, job = text.partition("\n  publish:\n")
    require(marker and not re.search(r"^  [\w-]+:\s*$", job, re.M), "review changed job layout")
    require(re.findall(r"^    if: (.+)$", job, re.M) == ["github.ref_name != 'v0.1.0'"],
            "0.1.0 publication hold missing or changed")
    require("contents: write" not in before and "gh release" not in before and
            "contents: write" in job and "gh release create" in job,
            "review publishing permissions and steps")


def check_policy(provenance):
    require(provenance["candidate"] == "0.1.0" and provenance["scope"] == "local only" and
            provenance["publication"] == "blocked" and
            provenance["signing"]["checksums"] == "unsigned" and
            provenance["signing"]["vsix"] == "unsigned", "unexpected release policy")


def must_reject(check, value):
    try:
        check(value)
    except ValueError:
        return
    raise AssertionError("negative control did not reject")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path)
    folder = parser.parse_args().assets.resolve()
    workflow = (ROOT / ".github/workflows/release.yml").read_text(encoding="utf8")
    check_workflow(workflow)
    must_reject(check_workflow, workflow.replace("!= 'v0.1.0'", "== 'v0.1.0'"))
    policy = json.loads((folder / "provenance.json").read_bytes())
    check_policy(policy)
    must_reject(check_policy, dict(policy, publication="approved"))
    report = json.loads((folder / "artifacts.json").read_bytes())
    require(policy["source"]["commit"] == report["revision"], "mixed source revisions")
    files = {}
    for line in (folder / "SHA256SUMS").read_text(encoding="utf8").splitlines():
        sha, name = line.split("  ", 1)
        require(Path(name).name == name and name not in files, name)
        h = hashlib.sha256()
        with (folder / name).open("rb") as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b""):
                h.update(block)
        require(h.hexdigest() == sha, "hash mismatch for " + name)
        files[name] = sha
    require(set(files) == {p.name for p in folder.iterdir() if p.is_file()} - {"SHA256SUMS"},
            "incomplete checksum list")
    require(all(files[row["file"]] == row["sha256"] for row in report["archives"]),
            "archive differs from release report")
    require(files["meo-0.1.0.vsix"] == report["vsix_sha256"], "wrong VSIX")
    require(not any(p.endswith((".sig", ".asc", ".p7s")) for p in files),
            "unexpected release signature, review before use")
    with zipfile.ZipFile(folder / "meo-0.1.0-docs.zip") as z:
        names = set(z.namelist())
        require(names == {p.relative_to(folder).as_posix() for p in (folder / "docs").rglob("*")
                          if p.is_file()}, "handbook inventory differs")
        for name in names:
            require(z.read(name) == (folder / name).read_bytes(), name)
    print("PASS local-only workflow and signing policy, two negative controls,",
          len(files), "release hashes and", len(names), "handbook files")


if __name__ == "__main__":
    main()
