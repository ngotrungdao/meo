"""Phase 25 offline project, snapshot, API and startup checks."""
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
import tempfile
import time

from tests.tooling.debugger.debug_engine_probe import Dap

ROOT = TESTS.parent
SNAPSHOT = ROOT / "scripts/package_snapshot.py"
API = ROOT / "scripts/package_api.py"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cache", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    times = {}

    def run(cwd, *command, status=0, contains="", label=None, error=b""):
        started = time.perf_counter()
        result = subprocess.run(command, cwd=cwd, capture_output=True, timeout=90)
        if label:
            times[label] = round(1000 * (time.perf_counter() - started), 1)
        out = result.stdout.decode("utf8", "replace").replace("\r\n", "\n")
        if result.returncode != status or contains not in out or error not in result.stderr:
            raise RuntimeError(f"{command} returned {result.returncode}: {out} {result.stderr!r}")
        return out

    with tempfile.TemporaryDirectory(prefix="meo onboarding ") as temp:
        root = Path(temp).resolve()
        dist = compiler.parent
        cc = dist / "llvm/bin/clang.exe" if os.name == "nt" else Path("/usr/bin/clang")
        flags = []
        if os.name == "nt":
            flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                     f"--sysroot={dist / 'mingw'}", f"--ld-path={dist / 'llvm/bin/ld.lld.exe'}",
                     "-rtlib=libgcc", "-static"]
        probe = root / ("templates.exe" if os.name == "nt" else "templates")
        run(root, cc, *flags, "-std=c99", "-I", ROOT / "compiler/include",
            ROOT / "tests/stdlib/packages/providers/phase25_allocations.c", "-o", probe)
        print(run(root, probe, contains="zero live allocations").splitlines()[-1])
        run(root, compiler, "--version", contains="stdlib revision")
        run(root, compiler, "--help", contains="create lib")
        for topic in "create run build check update test fmt doctor lsp debug".split():
            assert run(root, compiler, topic, "--help", contains="usage:") == run(
                root, compiler, "help", topic)
        run(root, compiler, "help", "typo", status=2)
        run(root, compiler, "doctor", contains="OK standard packages")
        run(root, compiler, "create", "lib", "consumer")
        lib = root / "consumer"
        run(root, compiler, "create", "lib", "consumer", status=1)
        run(lib / "example", compiler, "test", contains="1 passed")
        run(lib / "example", compiler, "run", contains="42")
        src = lib / "src/consumer/main.meo"
        src.write_text(src.read_text() + """
/// Throws: none
/// See: doubleValue
public int64 identity(int64 inputValue) { return inputValue; }
""", encoding="utf8")
        doc = run(lib, sys.executable, "-B", API, "--compiler", compiler, src,
                  label="cold_lsp_docs", contains="Example: doubleValue(21)")
        assert "int64 valueData" in doc and "Throws: none" in doc and "(#doublevalue)" in doc, doc
        run(root, compiler, "create", "cli", "demo")
        project = root / "demo"
        run(project, compiler, "build", label="clean")
        run(project, compiler, "build", label="unchanged")
        run(project, compiler, "run", "--", "--help", contains="Hello, --help!")
        source = project / "src/demo/main.meo"
        source.write_text(source.read_text().replace("Hello,", "Welcome,"), encoding="utf8")
        run(project, compiler, "build", label="edited")
        run(project, compiler, "run", contains="Welcome, world!")
        cache = root / "portable"
        shutil.copytree(args.cache, cache)
        manifest = project / "meo.toml"
        initial = manifest.read_text()
        with manifest.open("a") as out:
            out.write('\n[dependencies]\n')
            for name in ("catalog", "mathlib"):
                dest = project / "vendor" / name
                cmd = [sys.executable, "-B", SNAPSHOT, "vendor", name, "--cache", cache, "--out", dest]
                run(project, *cmd)
                run(project, *cmd, status=1)
                run(project, sys.executable, "-B", SNAPSHOT, "verify", name, dest)
                out.write(f'{name} = {{ path = "vendor/{name}" }}\n')
        catalog = project / "vendor/catalog"
        run(catalog, sys.executable, "-B", API, "--compiler", compiler,
            "src/catalog/main.meo", contains="K : hashable")
        source.write_text("""module demo;
import std.console { print };
import catalog;
import mathlib { doubleValue };
void main() {
    own Map<int64, string> titles = new Map<int64, string>();
    weak Map<int64, string> titlesView = &titles;
    catalog.add(titlesView, catalog.Entry<int64, string>(7, "Dune"));
    print(titles[7] ?? "missing");
    print(doubleValue(21));
}
""", encoding="utf8")
        run(project, compiler, "update")
        locked = ["build", "--locked", "--offline"]
        lock = (project / "meo.lock").read_bytes()
        clean = root / "relocated"
        shutil.copytree(project, clean, ignore=shutil.ignore_patterns("build"))
        shutil.rmtree(cache)
        run(clean, compiler, *locked, label="generic")
        run(clean, compiler, "run", contains="Dune\n42")
        assert (clean / "meo.lock").read_bytes() == lock
        dep = clean / "vendor/mathlib"
        verify = [sys.executable, "-B", SNAPSHOT, "verify", "mathlib", dep]
        extra = dep / "extra"
        extra.touch()
        run(clean, *verify, status=1, error=b"unexpected snapshot member")
        extra.unlink()
        api = dep / "src/mathlib/main.meo"
        api.write_text(api.read_text().replace("* 2", "* 3"))
        run(clean, *verify, status=1, error=b"digest mismatch")
        run(clean, compiler, "run", contains="Dune\n63")
        (clean / "meo.toml").write_text(initial)
        run(clean, compiler, *locked, status=1, error=b"meo.lock is stale")
        assert (clean / "meo.lock").read_bytes() == lock
        run(project, compiler, *locked)
        run(project, compiler, "build", "--debug")
        started = time.perf_counter()
        dap = Dap([str(compiler), "debug", "--dap"], project, root / "debug.log")
        try:
            result = dap.response(dap.send("initialize", {"adapterID": "lldb", "pathFormat": "path"}))
            assert result["success"], result
            times["dap_initialize"] = round(1000 * (time.perf_counter() - started), 1)
            dap.response(dap.send("disconnect", {}))
        finally:
            dap.close()
        print("PASS Phase 25 ms", json.dumps(times))


if __name__ == "__main__":
    main()
