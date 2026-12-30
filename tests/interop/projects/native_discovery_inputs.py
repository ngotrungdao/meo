"""Stage only the pinned Phase 15.1 headers from two local downloads."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import tarfile
import tempfile


PINS = TESTS.parent / "tests/baselines/native/windows-discovery.json"
TREE = "8455d8ade835a533a73535e2c9dd7d5347cf14711a983e594edeba78ba881d84"


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda: source.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def verify_inputs(inputs):
    """Check the staged set again on each target before invoking Clang."""
    h = hashlib.sha256()
    for name in sorted(p.relative_to(inputs).as_posix() for p in inputs.rglob("*")):
        path = inputs / name
        if path.is_symlink() or not path.resolve().is_relative_to(inputs.resolve()):
            raise ValueError(f"unexpected header link {name}")
        if path.is_file():
            h.update(f"{digest(path)}  {name}\n".encode())
    if h.hexdigest() != TREE:
        raise ValueError(f"{inputs}: expected the pinned Nuklear and LVGL header set")


def stage(nuklear, lvgl, output):
    pins = json.loads(PINS.read_bytes())["packages"]
    for prefix, path in (("nk", nuklear), ("lv", lvgl)):
        if digest(path) != pins[prefix]["input_sha256"]:
            raise ValueError(f"{path}: expected {pins[prefix]['upstream']} SHA-256")
    if output.exists():
        verify_inputs(output)
        return
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as scratch:
        headers = Path(scratch) / "headers"
        headers.mkdir()
        shutil.copyfile(nuklear, headers / "nuklear.h")
        with tarfile.open(lvgl, "r|gz") as archive:
            for entry in archive:
                if not entry.isfile():
                    continue
                path = PurePosixPath(entry.name).relative_to("lvgl-9.6.1")
                if ".." in path.parts or "\\" in entry.name or ":" in entry.name:
                    raise ValueError(entry.name)
                if path.suffix not in (".h", ".inc") or (
                        len(path.parts) > 1 and path.parts[0] not in ("include", "src")):
                    continue
                target = headers / "lvgl" / path
                target.parent.mkdir(parents=True, exist_ok=True)
                with archive.extractfile(entry) as source, target.open("xb") as dest:
                    shutil.copyfileobj(source, dest)
        verify_inputs(headers)
        headers.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--nuklear", type=Path, required=True)
    parser.add_argument("--lvgl", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    stage(args.nuklear, args.lvgl, args.output)
    print("PASS 810 pinned header inputs", TREE)
