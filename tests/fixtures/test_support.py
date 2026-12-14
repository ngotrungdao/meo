"""Helpers for compiler integration tests."""

import subprocess


def run_command(command, cwd, env=None):
    result = subprocess.run([str(argument) for argument in command], cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", env=env)
    return result.returncode, result.stdout.rstrip("\r\n")
