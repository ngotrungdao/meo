"""Run a project command and reject unexpected diagnostics."""
import re
import subprocess
from contextlib import contextmanager
from pathlib import Path
import tempfile
import sys


@contextmanager
def evidence_directory(prefix):
    """Keep the complete project and adapter logs when a regression fails."""
    temporary = tempfile.TemporaryDirectory(prefix=prefix)
    try:
        yield Path(temporary.name)
    except BaseException:
        temporary._finalizer.detach()
        print('Retained failure evidence:', temporary.name, file=sys.stderr)
        raise
    else:
        temporary.cleanup()


def replace_once(source, old, new):
    """Keep generated fixture mutations tied to exactly one source marker."""
    if source.count(old) != 1:
        raise RuntimeError(('expected one fixture marker', old, source.count(old)))
    return source.replace(old, new, 1)


def invoke(directory, *args, status=0):
    p = subprocess.run(args, cwd=directory, capture_output=True, text=True, timeout=60)
    if (p.returncode != status or re.search(
            r"ALARM|accounting mismatch|live allocation at exit|Sanitizer|runtime error:", p.stderr)):
        raise RuntimeError(p)
    return p
