"""Run a project command and reject unexpected diagnostics."""
import re
import subprocess


def invoke(directory, *args, status=0):
    p = subprocess.run(args, cwd=directory, capture_output=True, text=True, timeout=60)
    if (p.returncode != status or re.search(
            r"ALARM|accounting mismatch|live allocation at exit|Sanitizer|runtime error:", p.stderr)):
        raise RuntimeError(p)
    return p
