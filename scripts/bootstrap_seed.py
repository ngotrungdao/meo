"""Verify a selected immutable compiler seed; no acquisition, promotion or cleanup."""
import hashlib
import os
from pathlib import Path
import shutil

def file_digest(path):
    digest=hashlib.sha256()
    with path.open("rb") as source:
        for chunk in iter(lambda:source.read(1048576),b""):digest.update(chunk)
    return digest.hexdigest()

def verify_seed(compiler,spec,toolchain_root=None,clang=None):
    compiler=compiler.resolve(strict=True);base=compiler.parent
    if compiler.name!=spec["executable"]:raise ValueError("selected compiler name differs from pin")
    identity=spec["executable"]+"\n";seen=set()
    for item in spec["files"]:
        name=item["path"];part=Path(name);path=base/part
        if part.is_absolute() or ".." in part.parts or name in seen:raise ValueError("invalid seed file path")
        seen.add(name)
        if path.is_symlink() or not path.resolve(strict=True).is_relative_to(base):raise ValueError("seed path escape")
        digest=file_digest(path)
        if digest!=item["sha256"]:raise ValueError("seed mismatch: "+name)
        identity+=name+"\t"+digest+"\n"
    if hashlib.sha256(identity.encode()).hexdigest()!=spec["id"]:raise ValueError("seed identity mismatch")
    env=os.environ.copy()
    if spec["toolchain_env"]=="MEO_TOOLCHAIN_ROOT":
        env["MEO_TOOLCHAIN_ROOT"]=str((toolchain_root or Path(env.get("MEO_TOOLCHAIN_ROOT",base))).resolve(strict=True))
    else:
        env["MEO_CLANG"]=str((clang or Path(env.get("MEO_CLANG") or shutil.which("clang") or "/usr/bin/clang")).resolve(strict=True))
    for item in spec["toolchain_files"]:
        path=Path(env[spec["toolchain_env"]])
        if item["path"]:path=path/item["path"]
        if file_digest(path)!=item["sha256"]:raise ValueError("toolchain mismatch: "+str(path))
    return env
