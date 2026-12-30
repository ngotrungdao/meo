"""Exercise a verified host archive in isolation. No source-tree installation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

ROOT = TESTS.parent
from distribution import file_digest, verify_install
from package_vscode_extension import verify as verify_vsix
from package_windows_toolchain import verify_toolchain
from release_archive import archive_record, filename, host
from tests.support.runner import load_entries
from tests.platform.linux.linux_toolchain_tests import check_linux_toolchain
from tests.interop.projects.native_project_tests import check_installed_native


def clean_env(adapter):
    env = {k: v for k, v in os.environ.items()
           if not k.upper().startswith(("MEO_", "LLVM", "CLANG", "LLDB", "CPATH",
                                        "LIBRARY_PATH", "C_INCLUDE_PATH", "SDKROOT"))}
    if adapter:
        env["MEO_LLDB_DAP"] = str(adapter.resolve(strict=True))
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    env["PYTHONUTF8"] = "1"
    return env


def native_dependencies(root):
    if sys.platform.startswith("linux"):
        lib = root / "llvm/lib"
        for name in ("clang.real", "ld.lld"):
            result = subprocess.check_output(["ldd", root / "llvm/bin" / name],
                                             env=dict(os.environ, LD_LIBRARY_PATH=str(lib)),
                                             text=True)
            for line in result.splitlines():
                if "=>" not in line:
                    continue
                soname, resolved = line.strip().split(" => ")
                if soname in ("libc.so.6", "libm.so.6"):
                    continue
                if not resolved.startswith(str(lib) + "/"):
                    raise RuntimeError("unbundled Linux dependency: " + line)
        print("PASS Linux Clang/LLD non-system dependencies resolved inside archive")
    elif sys.platform == "darwin":
        if (root / "llvm").exists():
            raise RuntimeError("unexpected bundled Apple tools")
        for tool in (root / "meo", root / "meo-bind"):
            output = subprocess.check_output(["/usr/bin/otool", "-L", tool], text=True)
            for line in output.splitlines()[1:]:
                dependency = line.strip().split(" (", 1)[0]
                if dependency.startswith(("/usr/lib/", "/System/")):
                    continue
                raise RuntimeError("unexpected Mac dependency: " + dependency)
        print("PASS host Xcode profile without redistributed Apple tools")


def isolated_project(compiler, work, env):
    # Exercise the release compiler with no developer tools on PATH.
    empty = work / "empty"
    empty.mkdir()
    path = Path(os.environ["SystemRoot"]) / "System32" if os.name == "nt" else empty
    isolated = dict(env, PATH=str(path))
    if sys.platform == "darwin":
        isolated.update(MEO_CLANG="/usr/bin/clang", PATH="/usr/bin:/bin")
    for key in ("LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH"):
        isolated.pop(key, None)
    if sys.platform.startswith("linux"):
        check_linux_toolchain(compiler, work, isolated)
    if os.name == "nt":
        check_mingw(compiler, work, isolated)
    author = compiler.with_name("meo-bind" + compiler.suffix)
    subprocess.run([author, "--help"], cwd=work, env=isolated, check=True)
    check_installed_native(compiler, work, isolated)
    subprocess.run([compiler, "create", "cli", "shipped"], cwd=work, env=isolated, check=True)
    project = work / "shipped"
    folder = project / "src/shipped"
    source = folder / "main.meo"
    source.write_text('module shipped;\nimport std.console { print };\n'
                      'import std.process as p;\nvoid main() { print(add(40)); print(p.argumentAt(0)); }\n',
                      encoding="utf8")
    helper = folder / "extra.meo"
    good = b"module shipped;\nint64 add(int64 v_x) { return v_x + 2; }\n"
    helper.write_bytes(good)
    tests = project / "src/shipped_test"
    tests.mkdir()
    (tests / "main.meo").write_text("module shipped_test;\npublic bool test_good() { return true; }\n",
                                   encoding="utf8")

    def run(*args, reject=None):
        result = subprocess.run([compiler, *args], cwd=project, env=isolated, timeout=120,
                                stdin=subprocess.DEVNULL, capture_output=True)
        if reject is None:
            if result.returncode:
                raise RuntimeError(str(result))
        elif not result.returncode or reject not in result.stderr:
            raise RuntimeError(f"expected rejection {reject!r}: {result}")
        return result.stdout.decode("utf8").splitlines()

    suffix = compiler.suffix
    output = project / "build" / ("shipped"+suffix)
    debug = output.parent / "debug" / output.name
    sidecar = debug.with_suffix(".meodbg.json")
    run("check")
    run("build")
    if run("run", "--", "two words") != ["42", "two words"]:
        raise RuntimeError("wrong installed CLI output")
    if not any("PASS shipped_test::test_good" in line for line in run("test")):
        raise RuntimeError("installed test runner did not execute the new test")
    run("build", "--debug")
    before = {p: file_digest(p) for p in (output, debug, sidecar)}

    def unchanged():
        for path, value in before.items():
            if file_digest(path) != value:
                raise RuntimeError("previous output changed: " + str(path))

    helper.write_bytes(good.replace(b"v_x + 2", b"missing()"))
    for cmd in (("check",), ("build",), ("build", "--debug")):
        run(*cmd, reject=b"extra.meo:2")
        unchanged()
    helper.write_bytes(good)
    if os.name == "nt":
        adapter = compiler.parent / "llvm/bin/lldb-dap.exe"
        hidden = adapter.with_suffix(".held")
        adapter.rename(hidden)
        try:
            run("debug", "--dap", reject=b"LLDB DAP not found")
            unchanged()
        finally:
            hidden.rename(adapter)
    # A broken candidate cannot replace the last complete installation.
    library = compiler.parent / "stdlib"
    saved = compiler.parent / "saved-library"
    library.rename(saved)
    try:
        result = subprocess.run([compiler, "build"], cwd=project, env=isolated, capture_output=True)
        if not result.returncode or not result.stderr:
            raise RuntimeError("build escaped the extracted installation")
        unchanged()
    finally:
        saved.rename(library)
    if run("run", "--", "repaired") != ["42", "repaired"]:
        raise RuntimeError("restored installation did not recover")
    # Switch complete installations. Do not mix compilers and standard libraries.
    original = compiler.parent
    moved = work / "upgraded install"
    original.rename(moved)
    try:
        active = moved / compiler.name
        result = subprocess.run([active, "run", "--", "upgraded"], cwd=project,
                                env=isolated, capture_output=True, timeout=150)
        if result.returncode or result.stdout.splitlines() != [b"42", b"upgraded"] or b"ALARM" in result.stderr:
            raise RuntimeError(result)
    finally:
        moved.rename(original)
    if run("run", "--", "restored") != ["42", "restored"]:
        raise RuntimeError("failed to switch back to previous path")
    print("PASS relocated installation and switch back", flush=True)
    print("PASS offline project, check/build/run/test, rejected build, missing component and rollback",
          flush=True)


def check_mingw(compiler, work, env):
    # Check both supported layouts and absence without touching the real SDK.
    def doctor(exe, expected, code):
        result = subprocess.run([exe, "doctor"], cwd=work, env=env,
                                capture_output=True, text=True, timeout=30)
        if result.returncode != code or expected not in result.stdout or "ALARM" in result.stderr:
            raise RuntimeError(result)

    doctor(compiler, "OK MinGW", 0)
    with tempfile.TemporaryDirectory(dir=work) as folder:
        root = Path(folder)
        exe = root / compiler.name
        shutil.copyfile(compiler, exe)
        for name in ("stdlib/providers.toml", "stdlib/.meo-distribution.json",
                     "stdlib/default-bindings.toml", "llvm/bin/clang.exe", "llvm/bin/ld.lld.exe"):
            path = root / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        doctor(exe, "MISSING MinGW", 1)
        for name in ("mingw/include/stdio.h", "mingw/x86_64-w64-mingw32/include/stdio.h"):
            header = root / name
            header.parent.mkdir(parents=True)
            header.touch()
            doctor(exe, "OK MinGW (" + name + ")", 0)
            header.unlink()
    print("PASS doctor MinGW installed, flat, target-prefixed and missing headers")


def check_mac_author(compiler, work, env):
    # Ordinary projects above use system Clang. Native inspection requires
    # an explicit installation-local toolchain chosen by the author.
    root = compiler.parent
    setup = [sys.executable, "-B", ROOT / "scripts/package_posix_toolchain.py",
             "--platform", "macos", "--local-author", "--install", root]
    subprocess.run(setup, env=env, cwd=work, check=True, timeout=60)
    launcher = root / "llvm/bin/clang"
    sdk = root / "llvm/sysroot/MacOSX.sdk"
    original = file_digest(launcher), sdk.resolve(strict=True)
    result = subprocess.run(setup, env=env, cwd=work, capture_output=True, timeout=60)
    if not result.returncode or original != (file_digest(launcher), sdk.resolve(strict=True)):
        raise RuntimeError("author setup replaced an existing installation")
    subprocess.run([sys.executable, "-B", ROOT / "tests/stdlib/packages/installed_packages_tests.py",
                    "--compiler", compiler, "inspect"], cwd=work, env=env, check=True)
    print("PASS host Xcode author setup, repeat rejection and constants project")


def check_shutdown(root):
    # Look only for processes using this test's private installation.
    if os.name == "nt":
        script = ('Get-Process -Name meo,lldb-dap,lldb-server,clang,ld.lld -ErrorAction SilentlyContinue | '
                  'Where-Object { $_.Path -and $_.Path.StartsWith($env:MEO_TEST_ROOT) } | '
                  'Select-Object -ExpandProperty Id; exit 0')
        command = ["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", script]
    else:
        command = ["/bin/ps", "-axo", "pid=,command="]
    for attempt in range(5):
        procs = subprocess.check_output(command, env=dict(os.environ, MEO_TEST_ROOT=str(root)),
                                        text=True, errors="replace")
        left = [line for line in procs.splitlines() if line.strip() and (
            os.name == "nt" or str(root)+"/" in line)]
        if not left:
            print("PASS no remaining candidate processes", flush=True)
            return
        time.sleep(.3)
    raise RuntimeError("candidate process still running: " + str(left))


def suite(tier, compiler, work, env, code, vsix):
    entries = [row for row in load_entries() if row["tier"] == tier]
    if not entries:
        raise RuntimeError("empty inventory tier " + tier)
    values = dict(python=sys.executable, compiler=str(compiler), code=str(code), vsix=str(vsix))
    if tier == "engine":
        selected = subprocess.check_output([compiler, "debug", "--adapter-path"], env=env,
                                           cwd=work, text=True).strip()
        if os.name == "nt" and Path(selected) != compiler.parent / "llvm/bin/lldb-dap.exe":
            raise RuntimeError("unexpected Windows adapter " + selected)
        values["lldb"] = selected
    for row in entries:
        args = [arg.format(**values) for arg in row["command"]]
        args[2] = str(ROOT / args[2])
        subprocess.run(args, env=env, cwd=work, check=True)
        print("PASS", row["id"], flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--vsix", type=Path)
    parser.add_argument("--code", type=Path)
    parser.add_argument("--lldb-dap", type=Path)
    parser.add_argument("--engine", action="store_true")
    parser.add_argument("--editor", action="store_true")
    parser.add_argument("--locked-mac", action="store_true",
                        help="report native Undo separately if the macOS test window lacks focus")
    args = parser.parse_args()
    if args.locked_mac and (sys.platform != "darwin" or not args.editor):
        parser.error("--locked-mac requires --editor on macOS")
    archive = args.archive.resolve(strict=True)
    if archive.name != filename(host()):
        parser.error("expected " + filename(host()))
    if args.editor and not (args.vsix and args.code):
        parser.error("--editor requires both --vsix and --code")
    vsix = args.vsix.resolve(strict=True) if args.vsix else None
    code = args.code.resolve(strict=True) if args.code else None
    env = clean_env(args.lldb_dap)
    if args.locked_mac:
        env["MEO_TEST_LOCKED_MAC"] = "1"
    if vsix:
        verify_vsix(vsix)
    record = archive_record(archive)
    print(json.dumps(record), flush=True)
    with tempfile.TemporaryDirectory(prefix="Meo ship ") as directory:
        work = Path(directory).resolve()
        root = work / "install"
        root.mkdir()
        if os.name == "nt":
            with zipfile.ZipFile(archive) as src:
                src.extractall(root)
            verify_toolchain(root)
        elif sys.platform == "darwin":
            # Exercise the native installation path. Apple's Python 3.9
            # predates the tarfile data filter. archive_record has already
            # rejected special files, duplicate paths and external links.
            subprocess.run(["/usr/bin/tar", "-xzf", archive, "-C", root], check=True)
        else:
            with tarfile.open(archive) as src:
                src.extractall(root, filter="data")
        compiler = root / ("meo.exe" if os.name == "nt" else "meo")
        verify_install(root, ROOT)
        native_dependencies(root)
        isolated_project(compiler, work, env)
        if sys.platform == "darwin":
            check_mac_author(compiler, work, env)
        verify_install(root, ROOT)
        for probe in ("lsp_protocol_tests.py", "lsp_reuse_tests.py"):
            subprocess.run([sys.executable, "-B", TESTS / "tooling/lsp" / probe, "--compiler", compiler],
                           env=env, cwd=work, check=True)
        if args.engine:
            suite("engine", compiler, work, env, code, vsix)
        if args.editor:
            suite("editor", compiler, work, env, code, vsix)
        check_shutdown(work)
        if file_digest(archive) != record["sha256"]:
            raise RuntimeError("archive changed during verification")
    print("PASS extracted", host(), "candidate", flush=True)


if __name__ == "__main__":
    main()
