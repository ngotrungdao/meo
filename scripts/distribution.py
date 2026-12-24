#!/usr/bin/env python3
"""Build and verify the versioned Vo4 installation manifest."""

import argparse
import hashlib
import json
from pathlib import Path
import re
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parent.parent
MANIFEST = ".vo4-distribution.json"
FORMAT = 1


def file_digest(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return digest.hexdigest()


def tree_digest(root, exclude=()):
    root = Path(root)
    digest = hashlib.sha256()
    count = 0
    for path in sorted(p for p in root.rglob("*") if p.is_file()):
        relative = path.relative_to(root).as_posix()
        if relative in exclude or path.name in exclude:
            continue
        count += 1
        digest.update(relative.encode("utf-8") + b"\0")
        digest.update(file_digest(path).encode("ascii") + b"\n")
    return digest.hexdigest(), count


def stdlib_revision(root):
    path = Path(root) / "compiler/src/standard_packages.h"
    match = re.search(r"#define\s+VO4_STDLIB_REVISION\s+(\d+)", path.read_text(encoding="utf-8"))
    if not match:
        raise RuntimeError("missing VO4_STDLIB_REVISION")
    return int(match.group(1))


def components(source_root, installed_root, compiler):
    source_root, installed_root, compiler = map(Path, (source_root, installed_root, compiler))
    runtime_digest, runtime_files = tree_digest(source_root / "runtime")
    stdlib_digest, stdlib_files = tree_digest(installed_root, (MANIFEST, ".vo4-stdlib"))
    embedded = source_root / "compiler/src/embedded_basic.h"
    return {
        "compiler": {"path": compiler.name, "sha256": file_digest(compiler),
                     "bytes": compiler.stat().st_size},
        "runtime": {"sha256": runtime_digest, "files": runtime_files},
        "embedded_snapshot": {"path": "compiler/src/embedded_basic.h",
                              "sha256": file_digest(embedded)},
        "provider_catalog": {"path": "stdlib/providers.toml",
                             "sha256": file_digest(installed_root / "providers.toml")},
        "default_bindings": {"path": "stdlib/default-bindings.toml",
                             "sha256": file_digest(installed_root / "default-bindings.toml")},
        "installed_library": {"sha256": stdlib_digest, "files": stdlib_files},
    }


def set_digest(parts):
    canonical = json.dumps(parts, sort_keys=True, separators=(",", ":")).encode("ascii")
    return hashlib.sha256(canonical).hexdigest()


def build_manifest(source_root, installed_root, compiler):
    parts = components(source_root, installed_root, compiler)
    return {"format": FORMAT, "stdlib_revision": stdlib_revision(source_root),
            "components": parts, "set_sha256": set_digest(parts)}


def write_manifest(staged, compiler, output_name, source_root=ROOT):
    staged, compiler = Path(staged), Path(compiler)
    parts = components(source_root, staged, compiler)
    parts["compiler"]["path"] = output_name
    manifest = {"format": FORMAT, "stdlib_revision": stdlib_revision(source_root),
                "components": parts, "set_sha256": set_digest(parts)}
    (staged / MANIFEST).write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n",
                                   encoding="utf-8")
    return manifest


def verify_install(installed_root, source_root=None):
    installed_root = Path(installed_root)
    manifest_path = installed_root / "stdlib" / MANIFEST
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("format") != FORMAT:
        raise RuntimeError(f"unsupported distribution manifest format: {manifest.get('format')}")
    parts = manifest.get("components", {})
    compiler = installed_root / parts["compiler"]["path"]
    installed = installed_root / "stdlib"
    runtime = None
    embedded = None
    if source_root is not None:
        source_root = Path(source_root)
        runtime = tree_digest(source_root / "runtime")
        embedded = file_digest(source_root / "compiler/src/embedded_basic.h")
        if parts["runtime"] != {"sha256": runtime[0], "files": runtime[1]}:
            raise RuntimeError("runtime source does not match distribution manifest")
        if parts["embedded_snapshot"]["sha256"] != embedded:
            raise RuntimeError("embedded snapshot does not match distribution manifest")
        if parts["installed_library"] != dict(zip(("sha256", "files"),
                                                  tree_digest(source_root / "stdlib"))):
            raise RuntimeError("installed library differs from source standard library")
    if not compiler.is_file() or file_digest(compiler) != parts["compiler"]["sha256"]:
        raise RuntimeError("compiler does not match distribution manifest")
    if file_digest(installed / "providers.toml") != parts["provider_catalog"]["sha256"] or \
            file_digest(installed / "default-bindings.toml") != parts["default_bindings"]["sha256"]:
        raise RuntimeError("provider catalog or default bindings do not match distribution manifest")
    library_digest, library_files = tree_digest(installed, (MANIFEST, ".vo4-stdlib"))
    if parts["installed_library"] != {"sha256": library_digest, "files": library_files}:
        raise RuntimeError("installed library does not match distribution manifest")
    if manifest.get("set_sha256") != set_digest(parts):
        raise RuntimeError("distribution set digest does not match its components")
    return manifest


def measure(installed_root):
    installed_root = Path(installed_root)
    files = [p for p in installed_root.rglob("*") if p.is_file()]
    with tempfile.TemporaryDirectory() as directory:
        archive = Path(directory) / "installation.zip"
        with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as output:
            for path in sorted(files):
                output.write(path, path.relative_to(installed_root).as_posix())
        compressed = archive.stat().st_size
    return {"files": len(files), "installed_bytes": sum(p.stat().st_size for p in files),
            "compressed_bytes": compressed}


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--verify", type=Path, metavar="INSTALL")
    parser.add_argument("--source-root", type=Path, default=None)
    parser.add_argument("--measure", type=Path, metavar="INSTALL")
    args = parser.parse_args()
    if args.verify:
        manifest = verify_install(args.verify, args.source_root)
        print(f"PASS distribution set {manifest['set_sha256']} "
              f"stdlib revision {manifest['stdlib_revision']}")
    if args.measure:
        print(json.dumps(measure(args.measure), sort_keys=True))


if __name__ == "__main__":
    main()
