"""Canonical source identity shared by compiler bootstrap consumers."""
import hashlib

def fingerprint(root):
    digest=hashlib.sha256();inputs=[]
    for name in ("compiler","runtime","stdlib","driver"):
        inputs.extend(p for p in (root/name).rglob("*") if p.is_file() and p.suffix in {".c",".h",".inc",".meo",".toml",".json"})
    inputs.extend(root/"scripts"/name for name in ("build.py","compiler_sources.py","embed_basic.py"))
    for path in sorted(inputs,key=lambda p:p.relative_to(root).as_posix()):
        digest.update(path.relative_to(root).as_posix().encode()+b"\0")
        digest.update(hashlib.sha256(path.read_bytes().replace(b"\r\n",b"\n")).digest())
    return digest.hexdigest()
