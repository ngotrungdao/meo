"""Offline native adapters, with actual Meo callers on the installed toolchain."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import shutil
import subprocess
import tempfile

from tests.interop.providers.native_analysis_tests import open_diagnostics
from tests.interop.projects.native_project_tests import MAC, published, put


FIXTURES = TESTS / "interop/bindings/adapters145"
WINDOWS = os.name == "nt"


def run(*command, cwd, env, reject=None):
    result = subprocess.run(command, cwd=cwd, env=env, text=True, capture_output=True, timeout=120)
    if result.returncode != int(reject is not None) or (reject and reject not in result.stderr):
        raise RuntimeError((command, reject, result))
    return result.stdout.strip()


def project(compiler, root, name, settings, env):
    run(compiler, "create", "cli", name, cwd=root, env=env)
    app = root / name
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write("\n[native]\n" + settings)
    return app


def exercise(compiler, app, env, expected):
    run(compiler, "check", cwd=app, env=env)
    run(compiler, "build", cwd=app, env=env)
    actual = run(compiler, "run", cwd=app, env=env)
    if actual != expected:
        raise RuntimeError((app.name, expected, actual))


def events(compiler, root, env):
    native = 'source="adapter.h"\nheaders=["events.h"]\nunits=["events.c"]\n'
    app = project(compiler, root, "addapp", native, env)
    put(app / "adapter.h", "/* The independent unit implements the public declarations. */\n")
    for name in ("events.h", "events.c"):
        shutil.copyfile(FIXTURES / name, app / name)
    fixture = (FIXTURES / "eventapp.meo").read_text(encoding="utf8")
    api = """
public int64 key_code() {
    unsafe {
        int64 releases = sample_releases();
        own NativeResource queue = new NativeResource(sample_open(4), sample_close);
        if (!queue.isOpen()) { return -1; }
        EventSample keyValue = sample_poll(queue);
        queue.close();
        if (sample_live() != 0 || sample_releases() != releases + 1 || keyValue.kindValue != 1) {
            return -1;
        }
        return keyValue.firstValue;
    }
}
"""
    put(app / "src/addapp/main.meo", fixture.replace("module eventapp;", "module addapp;") + api)
    (app / "src/addapp_test").mkdir()
    put(app / "src/addapp_test/test.meo", """module addapp_test;
import addapp { key_code };
public bool test_copied_key() { return key_code() == 65; }
""")
    diagnostics = open_diagnostics(compiler, app, env)
    if diagnostics:
        raise RuntimeError(diagnostics)
    expected = "\n".join([
        "false", "0", "0", "1",  # null open, explicit and repeated close
        "1", "65", "1", "2", "-3", "19",  # copies remain usable after close
        "-1", "0", "0", "-1", "0", "0", "0", "0", "0",
        "1", "0", "2",  # live at throw, no live queue after catch, two releases
        "42", "-1",
    ])
    exercise(compiler, app, env, expected)
    run(compiler, "build", "--debug", cwd=app, env=env)
    debug = run(app / "build/debug" / ("addapp" + compiler.suffix), cwd=app, env=env)
    if debug != expected:
        raise RuntimeError(("debug events", expected, debug))
    tests = run(compiler, "test", cwd=app, env=env)
    if "PASS addapp_test::test_copied_key" not in tests.splitlines():
        raise RuntimeError(("missing copied key test", tests))

    # Build the same binding and key reader as an exported library without
    # the executable's console, exception demo or test entry.
    lib = root / "eventapp"
    (lib / "src/eventapp").mkdir(parents=True)
    put(lib / "meo.toml", '[package]\nname="eventapp"\nkind="library"\n[native]\n' + native)
    for name in ("adapter.h", "events.h", "events.c"):
        shutil.copyfile(app / name, lib / name)
    declarations = fixture.split("exception Stop", 1)[0].replace("import std.console { print };", "")
    put(lib / "src/eventapp/api.meo", declarations + api.replace("public int64", 'export "C" int64'))
    run(compiler, "build", cwd=lib, env=env)
    if not any(name.endswith((".dll", ".so", ".dylib")) for name in published(lib)):
        raise RuntimeError("missing event adapter library")
    before = published(app)
    header = app / "events.h"
    put(header, header.read_text().replace("int sample_fixed(int);", "int sample_fixed(int, ...);"))
    run(compiler, "build", cwd=app, env=env, reject="sample_fixed")
    if published(app) != before:
        raise RuntimeError("incompatible variadic header replaced the previous build")
    print("PASS synthetic tagged events, lifetime, fixed C adapters, variadic rejection, "
          "check, LSP, release, debug, test and library", flush=True)


def cpp(compiler, root, env):
    library = "bridge.dll" if WINDOWS else "libbridge.dylib" if MAC else "libbridge.so"
    app = project(compiler, root, "cppapp", f'headers=["bridge.h"]\nlibraries=["{library}"]\n', env)
    for name in ("bridge.h", "bridge.cpp"):
        shutil.copyfile(FIXTURES / name, app / name)
    # Build a third-party provider outside the Meo driver. The package ships
    # an ordinary prebuilt library. No C++ standard library headers are used.
    llvm = compiler.parent / "llvm"
    cc = llvm / "bin" / ("clang" + compiler.suffix)
    env = env.copy()
    if WINDOWS:
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 "--sysroot=" + str(compiler.parent / "mingw"),
                 "--ld-path=" + str(cc.parent / "ld.lld.exe"), "-rtlib=libgcc",
                 "-shared", "-static", "-Wl,--out-implib,bridge.lib"]
        runtime = ["-lstdc++", "-lwinpthread"]
        env["PATH"] = str(app) + os.pathsep + env["PATH"]
    elif MAC:
        flags = ["-dynamiclib", "-install_name", str(app / library)]
        runtime = ["-lc++"]
    else:
        flags = ["-shared", "-fPIC", "-Wl,-z,defs", "-Wl,-soname," + library]
        runtime = [llvm / "lib/libstdc++.so.6"]
        env["LD_LIBRARY_PATH"] = str(app)
    run(cc, *flags, "-std=c++14", "-fexceptions", "bridge.cpp", *runtime, "-o", library,
        cwd=app, env=env)
    put(app / "src/cppapp/main.meo", """module cppapp;
import std.console { print };
extern "C" c_int bridge_call(c_int modeValue);
extern "C" c_int bridge_live();
void main() {
    unsafe {
        print(bridge_call(0)); print(bridge_live());
        print(bridge_call(1)); print(bridge_live());
        print(bridge_call(2)); print(bridge_live());
        print(bridge_call(0)); print(bridge_live());
    }
}
""")
    exercise(compiler, app, env, "42\n0\n-7\n0\n-99\n0\n42\n0")
    print("PASS C++ provider, contained exceptions, stack unwinding and subsequent calls")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    args = parser.parse_args()
    binary = args.compiler.resolve(strict=True)
    environment = dict(os.environ)
    environment.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo adapters ") as directory:
        workspace = Path(directory).resolve()
        events(binary, workspace, environment)
        cpp(binary, workspace, environment)
