"""Bounded integer callback project and deterministic admission/retirement probe."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

FIXTURES = TESTS
PROBE = FIXTURES / "interop/events/retained146"

from tests.support.test_support import build_windows_executable


def run(*args, cwd, env, timeout=120):
    result = subprocess.run(args, cwd=cwd, env=env, text=True, capture_output=True,
                            timeout=timeout)
    if result.returncode:
        raise RuntimeError(result)
    return result


def project(compiler, root, env):
    run(compiler, "create", "cli", "queued", cwd=root, env=env)
    app = root / "queued"
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["callback_int64.h"]\n'
                       'units=["callback_int64_provider.c"]\n')
    (app / "bridge.h").write_text("/* Implemented in the provider unit. */\n", encoding="utf8")
    for name in ("callback_int64.h", "callback_int64_provider.c"):
        shutil.copyfile(input_path(name), app / name)
    source = (FIXTURES / "interop/callbacks/providers/callback_int64.meo").read_text(encoding="utf8")
    (app / "src/queued/main.meo").write_text("module queued;\n" + source, encoding="utf8")
    expected = ["false", "false", "true", "-9223372036854775808", "true",
                "caught", "9223372036854775807", "false", "2", "42", "4"]
    run(compiler, "check", cwd=app, env=env)
    run(compiler, "build", cwd=app, env=env)
    release = run(compiler, "run", cwd=app, env=env)
    run(compiler, "build", "--debug", cwd=app, env=env)
    debug = run(app / "build/debug" / ("queued" + compiler.suffix), cwd=app, env=env, timeout=30)
    for result in (release, debug):
        if result.stdout.splitlines() != expected:
            raise RuntimeError(result)
    print("PASS retained callback project, release and debug", flush=True)


def checked_runtime(compiler, root, env, sanitize, *, copied):
    source = FIXTURES / "memory/allocations/providers/allocation_probe.c" if copied else PROBE / "probe.c"
    fixture = FIXTURES / "interop/events/providers/retained_callback.meo" if copied else PROBE / "barriers.meo"
    run(compiler, "--emit-c", "--c-header", fixture.with_suffix(".h"), fixture,
        root / "program.c", cwd=root, env=env)
    binary = root / (("copied" if copied else "integer") + compiler.suffix)
    flags = ["-DMEO_RUNTIME_VALIDATE", "-DMEO_WORKERS=1", "-DISOLATE_PROBE",
             "-DMEO_REPORT_LIVE_BYTES"]
    if copied:
        flags += ["-DMEO_CALLBACK_PROBE"]
    if sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                  "-fno-omit-frame-pointer"]
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
    if os.name == "nt":
        build_windows_executable(compiler, binary, [source], root,
                                 include_dirs=[root, FIXTURES], extra_flags=flags)
    else:
        cc = os.environ.get("MEO_CLANG", "/usr/bin/clang")
        run(cc, "-std=c99", *flags, "-I", root, "-I", FIXTURES, source,
            "-pthread", "-lm", "-o", binary, cwd=root, env=env)
    result = run(binary, cwd=root, env=env, timeout=30)
    expected = ("12356\ncancelled\nnative drained" if copied else
                "starts=5 admitted=5 full=1 closed=4 delivered=3 drained=1")
    if (result.stdout.strip() != expected or "MEO still waiting" in result.stderr
            or not re.search(r"^peak [1-9]\d* final 0$", result.stderr, re.MULTILINE)):
        raise RuntimeError(result)
    if copied:
        print("PASS copied event limits, wrap, rejection, discard and retirement, zero live bytes")
    else:
        print(f"PASS integer callback barriers {expected}, allocation refund, zero live bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true", help="Linux ASan, LSan and UBSan probe")
    args = parser.parse_args()
    if args.sanitize and not sys.platform.startswith("linux"):
        parser.error("--sanitize requires Linux")
    compiler = args.compiler.resolve(strict=True)
    env = dict(os.environ)
    env.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo-retained-") as directory:
        root = Path(directory).resolve()
        project(compiler, root, env)
        checked_runtime(compiler, root, env, args.sanitize, copied=False)
        checked_runtime(compiler, root, env, args.sanitize, copied=True)
