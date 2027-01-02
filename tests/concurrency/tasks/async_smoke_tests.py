#!/usr/bin/env python3
"""Run the non-network async/concurrency smoke matrix through the runtime harness."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import json
import shutil
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
HARNESS = TESTS / "runtime/cases/run_runtime_cases.py"


def check_project(compiler, scratch):
    """Exercise the same modules through the installed package and CLI paths."""
    modules = ROOT / "tests/language/modules/projects"
    cases = json.loads(HARNESS.with_name("runtime_cases.json").read_text(encoding="utf-8"))
    expected = next(case["Output"] for case in cases if case["Name"] == "async_package")
    with tempfile.TemporaryDirectory(dir=scratch) as folder:
        root = Path(folder)
        project = root / "async_package"

        def invoke(*args, cwd=project, error=None):
            result = subprocess.run([compiler, *args], cwd=cwd, capture_output=True,
                                    text=True, timeout=60)
            if error is None:
                valid = result.returncode == 0 and not result.stderr
            else:
                valid = (result.returncode == 1 and error in result.stderr
                         and "main.meo:" in result.stderr)
            if not valid:
                raise RuntimeError(f"{args} ({result.returncode}): {result.stdout}{result.stderr}")
            return result.stdout

        invoke("create", "cli", project.name, cwd=root)
        lib = root / "jobs"
        (lib / "src/jobs").mkdir(parents=True)
        (lib / "meo.toml").write_text('[package]\nname = "jobs"\nkind = "library"\n', encoding="utf-8")
        shutil.copyfile(modules / "jobs/jobs.meo", lib / "src/jobs/jobs.meo")
        with (project / "meo.toml").open("a", encoding="utf-8") as manifest:
            manifest.write('\n[dependencies]\njobs = { path = "../jobs" }\n')
        source = project / "src/async_package/main.meo"
        shutil.copyfile(modules / "async_package/main.meo", source)
        (project / "async-input.txt").write_bytes(b"hello")
        invoke("check")
        invoke("build")
        output = invoke("run")
        if output != expected + "\n":
            raise RuntimeError(f"unexpected async project output: {output!r}")

        exe = project / "build" / (project.name + compiler.suffix)
        previous = exe.read_bytes()
        for scope in ("finally", "atomic"):
            prefix = "try {} " if scope == "finally" else ""
            source.write_text("module async_package;\nimport jobs;\nvoid main() {\n"
                              f'    {prefix}{scope} {{ jobs.loadAsync("async-input.txt"); }}\n'
                              "}\n", encoding="utf-8")
            diagnostic = f"call to 'loadAsync' may suspend via 'runAsync' and is not allowed in {scope}"
            invoke("check", error=diagnostic)
            invoke("build", error=diagnostic)
            if exe.read_bytes() != previous:
                raise RuntimeError(f"rejected {scope} build replaced the executable")

        # Compile only. A service cannot hand an accepted strong local to
        # another task through a capture. Never run this networking source.
        factory = '''module async_package;
import std.net;
void main() {
    own net.TcpListener listener = net.listen("127.0.0.1");
}
'''
        source.write_text(factory, encoding="utf-8")
        for command in ("check", "build"):
            invoke(command, error="listen expects 2 factory arguments")
            if exe.read_bytes() != previous:
                raise RuntimeError("invalid factory replaced the executable")

        # Exercise both direct and receiver factory lowering without opening
        # a socket. A prior rejected factory must leave no provider state.
        source.write_text(factory.replace('"127.0.0.1");', '"127.0.0.1", 0);\n'
                                          '    own net.TcpStream peerOwner = listener.acceptAsync(1);'),
                          encoding="utf-8")
        invoke("check")
        invoke("build")
        source.write_text("""module async_package;
import std.net;
void main() {
    own net.TcpListener listener = net.listen("127.0.0.1", 0);
    own net.TcpStream peerOwner = listener.acceptAsync(1);
    own Task<void> handler = async { peerOwner.close(); };
    await handler;
}
""", encoding="utf-8")
        invoke("check", error="closure cannot capture strong owner 'peerOwner'")
    print("PASS async package project, suspension and capture diagnostics, rollback", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--scratch", type=Path, required=True)
    args = parser.parse_args()
    scratch = args.scratch.resolve()
    scratch.mkdir(parents=True, exist_ok=True)
    check_project(args.compiler.resolve(), scratch)
    command = [
        sys.executable, str(HARNESS),
        "--compiler", str(args.compiler.resolve()),
        "--scratch", str(scratch),
        "--smoke",
    ]
    if sys.platform == "darwin":
        command.extend(["--cc", str(args.cc.resolve())])
    else:
        command.extend(["--clang", str(args.cc.resolve())])
    if sys.platform == "win32":
        sysroot = args.cc.resolve().parent.parent.parent / "mingw"
        if not sysroot.is_dir():
            raise RuntimeError(f"Windows async smoke requires MinGW sysroot: {sysroot}")
        command.extend(["--sysroot", str(sysroot)])
    result = subprocess.run(command, cwd=ROOT)
    if result.returncode:
        return result.returncode
    print("PASS non-network async runtime smoke")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
