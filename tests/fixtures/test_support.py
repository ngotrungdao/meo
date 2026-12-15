"""Helpers for compiler integration tests."""

import os
from pathlib import Path
import subprocess


def run_command(command, cwd, env=None):
    result = subprocess.run([str(argument) for argument in command], cwd=cwd,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding="utf-8", errors="replace", env=env)
    return result.returncode, result.stdout.rstrip("\r\n")


def windows_clang_environment(clang):
    env = dict(os.environ)
    for name in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH",
                 "OBJCPLUS_INCLUDE_PATH", "LIBRARY_PATH", "COMPILER_PATH", "GCC_EXEC_PREFIX",
                 "CCC_OVERRIDE_OPTIONS", "CLANG_CONFIG_FILE", "SDKROOT", "LIB", "INCLUDE",
                 "LINK", "CL", "_CL_"):
        env.pop(name, None)
    windows = Path(os.environ["SystemRoot"])
    env["PATH"] = os.pathsep.join(map(str, (clang.parent, windows / "System32", windows)))
    return env
