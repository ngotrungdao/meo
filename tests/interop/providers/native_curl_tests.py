"""Check a C write callback with fixed chunks and an optional local libcurl file transfer."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_project_tests import published, put

FIXTURES = TESTS
SAMPLES = FIXTURES / "interop/providers/curl146"


def provider():
    # Avoid searching PATH or executing the curl command. The macOS system
    # library may be in the dyld shared cache without a visible file.
    if sys.platform == "darwin":
        return "/usr/lib/libcurl.4.dylib"
    if os.name == "nt":
        locations = [Path("C:/Program Files/Git") / target / "bin/libcurl-4.dll"
                     for target in ("ucrt64", "mingw64")]
    else:
        locations = [Path("/usr/lib/x86_64-linux-gnu/libcurl.so.4")]
    return next((str(lib) for lib in locations if lib.is_file()), None)


def exercise(compiler, work, library):
    env = dict(os.environ)
    for key in ("MEO_CLANG", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH"):
        env.pop(key, None)
    app, pkg = work / "addapp", work / "curlcopy"

    def run(*args, cwd=app, error=None):
        result = subprocess.run(args, cwd=cwd, env=env, text=True, timeout=120, capture_output=True)
        first = result.stderr.partition("\n")[0]
        if result.returncode != int(error is not None) or (error and
                (error not in first or "main.meo:3:" not in first or result.stdout)):
            raise RuntimeError(result)
        return result.stdout.splitlines()

    run(compiler, "create", "cli", "addapp", cwd=work)
    (pkg / "src/curlcopy").mkdir(parents=True)
    put(pkg / "meo.toml", '[package]\nname="curlcopy"\nkind="library"\n'
        '[native]\nsource="bridge.h"\nunits=["adapter.c"]\n')
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write('\n[dependencies]\ncurlcopy={path="../curlcopy"}\n')
    payload = work / "binary payload"
    payload.write_bytes(b"A\0BCD")
    settings = "#define HAVE_CURL 0\n"
    if library:
        prefix = "L" if os.name == "nt" else ""
        settings = ("#define HAVE_CURL 1\n"
                    f"#define CURL_LIBRARY {prefix}{json.dumps(library)}\n"
                    f"#define LOCAL_URI {json.dumps(payload.as_uri())}\n")
    put(pkg / "local.h", settings)
    put(pkg / "bridge.h", "int curl_copy(int, int, uint8_t *, int);\n")
    shutil.copyfile(SAMPLES / "adapter.c", pkg / "adapter.c")
    module = pkg / "src/curlcopy/api.meo"
    shutil.copyfile(SAMPLES / "curlcopy.meo", module)
    entry = app / "src/addapp/main.meo"
    source = ('module addapp;\nimport std.console { print };\nimport curlcopy { verify };\n'
              'void main() { print(verify(0));' + (' print(verify(1));' if library else '') + ' }\n')
    put(entry, source)
    (app / "src/addapp_test").mkdir()
    put(app / "src/addapp_test/test.meo", "module addapp_test;\nimport curlcopy { verify };\n"
        "public bool test_write() { return verify(0) == 5" +
        (" && verify(1) == 5" if library else "") + "; }\n")
    before = _snapshot(work)
    run(compiler, "check")
    diagnostics = open_diagnostics(compiler, app, env)
    if diagnostics or _snapshot(work) != before:
        raise RuntimeError(("expected read-only analysis", diagnostics))
    run(compiler, "build")
    expected = ["5", "5"] if library else ["5"]
    actual = run(compiler, "run")
    if actual != expected:
        raise RuntimeError(("fixture and file results", expected, actual, library))
    run(compiler, "build", "--debug")
    debug = run(app / "build/debug" / ("addapp" + compiler.suffix))
    if debug != expected:
        raise RuntimeError(("debug", expected, debug))
    if "PASS addapp_test::test_write" not in "\n".join(run(compiler, "test")):
        raise RuntimeError("missing write callback test")
    print("PASS offline chunk fixture, byte counts, short write, abort, overflow, cancellation, rollback and reuse",
          flush=True)
    if library:
        print("PASS real libcurl file-only transfer, setup failure, cancellation, short write and abort:",
              library, flush=True)
    else:
        print("SKIP real libcurl: no supported local provider at the fixed paths", flush=True)

    # A queue admission result cannot satisfy a synchronous visitor. Keep
    # the existing rejected parameter and result cases on the package path.
    saved = published(app)
    for kind, message in (("parameter", "cannot use a Meo callable as a C function pointer"),
                          ("result", "a Meo callable cannot be returned as a C function pointer")):
        rejected = (input_path(f'reject_sync_callback_{kind}.meo')).read_text(encoding="utf8")
        put(entry, "module addapp;\n" + rejected)
        before = _snapshot(work)
        run(compiler, "check", error=message)
        diagnostics = open_diagnostics(compiler, app, env)
        if (not diagnostics or message not in diagnostics[0]["message"] or
                diagnostics[0]["range"]["start"]["line"] != 2):
            raise RuntimeError(("expected synchronous callback rejection", diagnostics))
        if _snapshot(work) != before:
            raise RuntimeError("rejected analysis changed the project")
        for command in (("build",), ("build", "--debug"), ("run",)):
            run(compiler, *command, error=message)
            if saved != published(app):
                raise RuntimeError(("rejected callback replaced previous outputs", command))
    put(entry, source)
    if run(compiler, "run") != expected:
        raise RuntimeError("repaired callback project did not recover")
    put(module, module.read_text(encoding="utf8").replace("public int64", 'export "C" int64'))
    run(compiler, "build", cwd=pkg)
    if not any(path.endswith((".dll", ".so", ".dylib")) for path in published(pkg)):
        raise RuntimeError("missing curlcopy library")
    print("PASS check, LSP, release, debug, test, library and both synchronous callback rejections")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--require-real", action="store_true")
    args = parser.parse_args()
    library = provider()
    if args.require_real and not library:
        parser.error("no local libcurl provider at the supported paths")
    with tempfile.TemporaryDirectory(prefix="meo curl ") as folder:
        exercise(args.compiler.resolve(strict=True), Path(folder).resolve(), library)
