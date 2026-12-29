#!/usr/bin/env python3
"""Check tag, source-matched editor package and downloaded host archives."""

import argparse
import json
import os
from pathlib import Path

from distribution import file_digest
from package_vscode_extension import verify as verify_vsix
from release_archive import archive_record, tagged_revision


ROOT = Path(__file__).resolve().parents[1]


def check_assets(folder, version, revision):
    head = tagged_revision()
    if revision and revision != head:
        raise RuntimeError("requested release commit differs from tagged HEAD")
    revision = head
    vsix = folder / f"meo-{version}.vsix"
    verify_vsix(vsix)
    records = [archive_record(folder / f"meo-{version}-{suffix}") for suffix in
               ("windows-x64.zip", "linux-x64.tar.gz", "macos-arm64.tar.gz")]
    if any(item["revision"] != revision or not item["author_sha256"] for item in records):
        raise RuntimeError("missing author or incorrect source revision in host archive")
    report = {"release": version, "revision": revision,
              "vsix_sha256": file_digest(vsix), "archives": records}
    text = json.dumps(report, indent=2) + "\n"
    print(text)
    (folder / "artifacts.json").write_text(text, encoding="utf-8")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--tag", default=os.environ.get("GITHUB_REF_NAME", ""),
                        help="release tag; defaults to GITHUB_REF_NAME")
    parser.add_argument("--assets", type=Path, help="verify downloaded archives before publishing")
    parser.add_argument("--revision", default=os.environ.get("GITHUB_SHA"),
                        help="local source revision or working-tree label (defaults to GITHUB_SHA)")
    args = parser.parse_args()
    package = json.loads(
        (ROOT / "editors/vscode/package.json").read_text(encoding="utf-8"))
    version = package["version"]
    expected = "v" + version
    if args.tag != expected:
        raise SystemExit(
            f"release tag '{args.tag}' does not match VSIX version '{version}' "
            f"(expected '{expected}')")
    if args.assets:
        check_assets(args.assets, version, args.revision)
    print(f"PASS release tag {args.tag} matches VSIX version {version}")


if __name__ == "__main__":
    main()
