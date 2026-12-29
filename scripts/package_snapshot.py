"""Materialize reviewed, source-only Git trees. All operations are offline."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import stat
import subprocess
import tempfile

CAT = json.loads(Path(__file__).with_name("catalogue.json").read_text(encoding="utf-8-sig"))


def verify(root, entry):
    expected = set(entry["files"])
    directories = {d.as_posix() for p in expected for d in Path(p).parents}

    def visit(path):
        rel = path.relative_to(root).as_posix()
        info = path.lstat()
        if stat.S_ISLNK(info.st_mode) or getattr(info, "st_file_attributes", 0) & 1024:
            raise ValueError(f"link in snapshot: {path}")
        if stat.S_ISDIR(info.st_mode) and rel in directories:
            for child in path.iterdir():
                visit(child)
        elif stat.S_ISREG(info.st_mode) and rel in expected and info.st_size <= 1024**2:
            if hashlib.sha256(path.read_bytes()).hexdigest() != entry["files"][rel]:
                raise ValueError(f"digest mismatch: {path}")
            expected.remove(rel)
        else:
            raise ValueError(f"unexpected snapshot member: {path}")
    visit(root)
    if expected:
        raise ValueError(f"missing snapshot files: {sorted(expected)}")


def materialize(args):
    entry = CAT["packages"][args.name]
    if args.command == "verify":
        verify(args.directory, entry)
        return args.directory
    cache = args.cache / CAT["version"] / args.name
    if args.command == "seed":
        def git(*command):
            return subprocess.check_output(["git", "--no-replace-objects", "-C", str(args.repo),
                                            *command], timeout=15,
                                           env=dict(os.environ, GIT_NO_LAZY_FETCH="1"))
        ref = CAT["version"] + ":" + entry["path"]
        if git("rev-parse", ref).decode().strip() != entry["tree"]:
            raise ValueError("unexpected Git tree")
        files = {}
        for record in git("ls-tree", "-rz", ref).split(b"\0")[:-1]:
            meta, name = record.decode().split("\t", 1)
            mode, kind, oid = meta.split()
            if mode != "100644" or kind != "blob" or name not in entry["files"]:
                raise ValueError(f"unreviewed Git member: {name}")
            files[name] = git("cat-file", "blob", oid)
        destination = cache
        if destination.exists():
            verify(destination, entry)
            return destination
    else:
        verify(cache, entry)
        files = {name: (cache / name).read_bytes() for name in entry["files"]}
        destination = args.out
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=str(destination.parent)) as temp:
        stage = Path(temp) / "snapshot"
        for name, data in files.items():
            path = stage / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(data)
        verify(stage, entry)
        if os.path.lexists(destination):
            raise ValueError(f"destination already exists: {destination}")
        stage.rename(destination)
    return destination


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for action in ("seed", "vendor", "verify"):
        sub = commands.add_parser(action)
        sub.add_argument("name", choices=CAT["packages"])
        if action == "verify":
            sub.add_argument("directory", type=Path)
        else:
            sub.add_argument("--cache", type=Path, required=True)
            sub.add_argument("--repo" if action == "seed" else "--out", type=Path, required=True)
    options = parser.parse_args()
    try:
        print(materialize(options))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        parser.exit(1, f"{options.name}: {error}\n")
