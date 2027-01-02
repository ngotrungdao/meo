"""Bounded offline worker and readiness cancellation tests for installed Meo."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import sys
import tempfile

from tests.interop.projects.native_delivery_tests import run
from tests.interop.projects.native_project_tests import published, put
from tests.support.test_support import build_windows_executable

FIXTURES = TESTS / "interop/events/worker146"


def project(compiler, root):
    run(compiler, "create", "cli", "workerapp", cwd=root)
    app = root / "workerapp"
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="worker.h"\n')
    put(app / "worker.h", """#include <stdint.h>
static int64_t staged_step(uint8_t *bytes, int64_t length) {
    if (length != 2) return -7;
    uint8_t previous = bytes[0];
    bytes[0] = previous + 1;
    bytes[1] = 88;
    return previous == 41 ? 1 : -6;
}
""")
    main = app / "src/workerapp/main.meo"
    source = """module workerapp;
import std.console { print };
extern "C" int64 staged_step(c_inout uint8 bytesValue, int64 lengthValue);
void main() {
    own NativeBuffer bytesOwner = new NativeBuffer(2);
    bytesOwner[0] = 41;
    bytesOwner[1] = 99;
    unsafe {
        print(bytesOwner.runAsync(staged_step, 0));
        print(bytesOwner[0]);
        print(bytesOwner.runAsync(staged_step, -1));
        print(bytesOwner[0]);
        print(bytesOwner[1]);
        print(bytesOwner.runAsync(staged_step, -1));
        print(bytesOwner[0]);
        print(bytesOwner[1]);
    }
}
"""
    put(main, source)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    result = run(compiler, "run", cwd=app)
    if result.splitlines() != ["-2", "41", "1", "42", "99", "-6", "42", "99"]:
        raise RuntimeError(f"unexpected staged worker output {result!r}")
    before = published(app)
    put(main, source.replace("c_inout uint8", "c_in uint8"))
    run(compiler, "build", cwd=app, error="runAsync requires an extern C int64 adapter")
    if not before or published(app) != before:
        raise RuntimeError("rejected worker declaration changed published files")


def offline_probe(compiler, root, sanitize):
    # Select the production readiness runtime. probe.c replaces the generated
    # entry point, so neither a network call nor a reactor is started.
    module = root / "offline"
    module.mkdir()
    put(module / "main.meo", """module offline;
import std.net as net;
void main() { own net.TcpListener listener = net.listen("127.0.0.1", 0); }
""")
    run(compiler, "--emit-c", module / "main.meo", root / "program.c", cwd=root)
    probe = root / ("probe" + compiler.suffix)
    fixture = FIXTURES / "probe.c"
    flags = ["-DMEO_RUNTIME_VALIDATE"]
    env = dict(os.environ)
    if sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                  "-fno-omit-frame-pointer"]
        env["ASAN_OPTIONS"] = "detect_leaks=1:halt_on_error=1"
    if os.name == "nt":
        build_windows_executable(compiler, probe, [fixture, "-lws2_32"], root,
                                 include_dirs=[root], extra_flags=flags)
    else:
        cc = env.get("MEO_CLANG", "/usr/bin/clang")
        run(cc, *flags, "-I", root, fixture, "-pthread", "-lm", "-o", probe, cwd=root)
    if run(probe, cwd=root, env=env) != "PASS offline worker and readiness":
        raise RuntimeError("missing worker or readiness completion")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true", help="Linux ASan, LSan and UBSan probe")
    args = parser.parse_args()
    if args.sanitize and not sys.platform.startswith("linux"):
        parser.error("--sanitize requires Linux")
    with tempfile.TemporaryDirectory(prefix="meo-worker-") as directory:
        project(args.compiler.resolve(), Path(directory))
        offline_probe(args.compiler.resolve(), Path(directory), args.sanitize)
    print("PASS native worker project and offline cancellation")
