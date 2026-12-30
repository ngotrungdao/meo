"""Native project inputs, publication snapshots and provider invocations."""
import hashlib
import os
from pathlib import Path
import re
import subprocess
import sys

TOOL = Path(__file__).resolve().parents[2] / "scripts/native_review.py"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def put(path, source):
    path.write_bytes(source.encode())


def published(app):
    folder = app / "build"
    return {p.relative_to(folder).as_posix(): digest(p) for p in folder.rglob("*") if p.is_file()}


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def run_native(*args, cwd, error=None, env=None):
    author = os.environ.get("MEO_TEST_AUTHOR")
    native = author and len(args) >= 3 and args[:2] == (sys.executable, "-B") and Path(args[2]) == TOOL
    if native:
        args = (author, *args[3:])
        env = dict(os.environ if env is None else env, MEO_BIND_REPORT="1")
    p = subprocess.run(args, cwd=cwd, timeout=120, text=True, capture_output=True, env=env)
    if native:
        if os.environ.get("MEO_TEST_LEDGER") == "probe":
            evidence = re.search(r"(?m)^peak [1-9]\d* final 0\nallocation attempts [1-9]\d*\n\Z", p.stderr)
        else:
            evidence = "meo-bind: live tables=0 children=0 directories=0" in p.stderr
        if not evidence:
            raise RuntimeError(("missing cleanup evidence", args, p.returncode, p.stderr[-500:]))
        marker = os.environ.get("MEO_TEST_SELECTION")
        if marker:
            Path(marker).write_text(author, encoding="utf8")
    if (error is None and p.returncode) or (error is not None and
            (not p.returncode or error not in p.stderr)):
        raise RuntimeError((args, error, p.returncode, p.stdout[-300:], p.stderr[-1000:]))
    return p.stdout.strip()
