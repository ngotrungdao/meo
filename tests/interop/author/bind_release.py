"""Exercise the installed release format with an independent consumer tree."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile

from tests.interop.author.bind_candidate import fingerprint, require, run


def exercise(compiler, reference, candidate, root):
    run(compiler, "create", "cli", "reader", cwd=root)
    image = root / "reader"
    run(compiler, "update", cwd=image)
    run(compiler, "build", "--locked", "--offline", cwd=image)
    run(compiler, "run", cwd=image)
    clang = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    target = subprocess.check_output([clang, "-dumpmachine"], text=True).strip()
    platform = {"darwin":"macos","win32":"windows","linux":"linux"}[sys.platform]
    platform += "-" + target.split("-")[0].replace("aarch64","arm64")
    (image/"empty").mkdir()
    empty = sorted(p.relative_to(image).as_posix() for p in image.rglob("*")
                   if p.is_dir() and not any(p.iterdir()))
    files = {p.relative_to(image).as_posix():fingerprint(p)
             for p in image.rglob("*") if p.is_file()}
    receipt = dict(format="meo-native-release-1",target=target,configuration=dict(platform=platform),
                   files=files,empty=empty)
    data = json.dumps(receipt,sort_keys=True,separators=(",",":")).encode()
    pin = hashlib.sha256(data).hexdigest()
    (image/"receipt.json").write_bytes(data)
    moved = root / "relocated release"
    image.rename(moved)

    def compare(status, digest=pin, match=True):
        results = []
        for tool in (reference, candidate):
            p = subprocess.run([tool,"--compiler",compiler,"verify-release",moved,"--digest",digest],
                               cwd=root,capture_output=True,timeout=60)
            require(p.returncode == status and not p.stdout,p)
            results.append(p.stderr)
        if match:
            require(results[0] == results[1],results)

    compare(0)
    compare(1,"0"*64)
    path = moved/"receipt.json"
    path.write_bytes(b"{")
    compare(1)
    bad = json.dumps(dict(receipt,target="other")).encode()
    path.write_bytes(bad)
    compare(1,hashlib.sha256(bad).hexdigest())
    path.write_bytes(data)
    extra = moved/"extra"
    extra.write_bytes(b"")
    compare(1)
    extra.unlink()
    (moved/"empty").rmdir()
    compare(1)
    (moved/"empty").mkdir()
    entry = moved/"src/reader/main.meo"
    source = entry.read_bytes()
    entry.unlink()
    compare(1)
    entry.write_bytes(source+b" ")
    compare(1)
    entry.write_bytes(source)
    os.link(entry,extra)
    compare(1,match=False)
    extra.unlink()
    if os.name != "nt":
        extra.symlink_to(entry)
        compare(1,match=False)
        extra.unlink()
    compare(0)
    print("PASS relocated receipt, trusted digest, target, both inventory directions, links and retry",flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    for name in ("compiler","reference","candidate"):
        parser.add_argument("--"+name,type=Path,required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="release parity ") as directory:
        exercise(args.compiler.resolve(),args.reference.resolve(),args.candidate.resolve(),Path(directory).resolve())
