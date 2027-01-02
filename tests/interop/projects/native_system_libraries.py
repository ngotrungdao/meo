"""Exercise real system libraries through C units, separately from archive validation."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

from tests.interop.providers.native_analysis_tests import open_diagnostics


FIXTURES = TESTS
MAC = sys.platform == "darwin"
SQLITE = """module dbprobe;
extern "C" c_int sqlite_lifetime();
public int64 verify() {
    unsafe { return sqlite_lifetime(); }
}
"""
ZLIB = """module zipprobe;
extern "C" c_long system_zlib(c_in uint8[] inputValue, c_unsigned_long lengthValue,
    c_inout uint8[] outputValue, c_unsigned_long capacityValue);
public int64 verify() {
    own NativeBuffer inputOwner = new NativeBuffer(3);
    inputOwner[0] = 97;
    inputOwner[1] = 98;
    inputOwner[2] = 99;
    own NativeBuffer output = new NativeBuffer(3);
    int64 crc = 0;
    unsafe { crc = system_zlib(inputOwner, 3, output, 3); }
    if (crc < 0) { return crc; }
    if (output.readUtf8(0, 3) != "abc") { return -8; }
    return crc;
}
"""


def sqlite_metrics(case, errors):
    """Each meo run starts a new process with its own SQLite memory high-water mark."""
    fields = ("sqlite_peak_bytes sqlite_live_bytes shutdown_status opens closes prepared "
              "finalized scratch_allocations scratch_frees memcpy_calls memcpy_bytes "
              "transient_binds transient_bytes").split()
    parts = errors[0].split() if len(errors) == 1 else []
    if len(parts) != len(fields) + 3 or parts[:2] != ["MEO", "SQLite"]:
        raise RuntimeError((case, errors))
    metrics = dict(zip(fields, map(int, parts[3:])))
    statements = 1 if case == "scalar" else 2
    payloads = 0 if case == "scalar" else 2
    expected = dict(sqlite_live_bytes=0, shutdown_status=0, opens=1, closes=1,
                    prepared=statements, finalized=statements,
                    scratch_allocations=payloads, scratch_frees=payloads,
                    memcpy_calls=payloads * 2, memcpy_bytes=payloads * 6,
                    transient_binds=payloads, transient_bytes=payloads * 3)
    if metrics["sqlite_peak_bytes"] < 0 or any(metrics[k] != v for k, v in expected.items()):
        raise RuntimeError((case, metrics))
    if not metrics["sqlite_peak_bytes"]:
        metrics.update(sqlite_peak_bytes=None, sqlite_live_bytes=None,
                       memory_unavailable="Provider high-water counter returned zero during use")
    return dict(version=parts[2], **metrics)


def exercise(compiler, work, name, adapter, prototype, code, expected, report=None):
    root = work / name
    root.mkdir()
    app, package = root / "addapp", root / name
    env = dict(os.environ)
    for key in ("MEO_CLANG", "LD_LIBRARY_PATH", "DYLD_LIBRARY_PATH", "DYLD_FRAMEWORK_PATH",
                "CPATH", "C_INCLUDE_PATH", "SDKROOT", "MEO_TRACE_NATIVE_BYTES", "MEO_SQLITE_CASE"):
        env.pop(key, None)

    def run(*cmd, cwd=app, trace=False, case=None):
        environment = env.copy()
        if trace:
            environment["MEO_TRACE_NATIVE_BYTES"] = "1"
        if case:
            environment["MEO_SQLITE_CASE"] = case
        start = time.monotonic()
        result = subprocess.run(cmd, cwd=cwd, env=environment, text=True, timeout=120,
                                stdin=subprocess.DEVNULL, capture_output=True)
        elapsed = round((time.monotonic() - start) * 1000, 2)
        errors = [line for line in result.stderr.splitlines()
                  if not (MAC and line.endswith(": replacing existing signature"))]
        if result.returncode:
            raise RuntimeError(result)
        if trace:
            if len(errors) != 1 or not re.fullmatch(r"MEO generated C bytes: [1-9][0-9]*", errors[0]):
                raise RuntimeError(result)
            report.update(clean_build_ms=elapsed, generated_c_bytes=int(errors[0].split()[-1]))
        elif case:
            report[case] = sqlite_metrics(case, errors)
        elif errors:
            raise RuntimeError(result)
        return result.stdout.splitlines()

    run(compiler, "create", "cli", "addapp", cwd=root)
    api = package / "src" / name / "api.meo"
    api.parent.mkdir(parents=True)
    api.write_text(code, encoding="utf8")
    shutil.copyfile(input_path(adapter), package / adapter)
    (package / "bridge.h").write_text(prototype + "\n", encoding="utf8")
    (package / "meo.toml").write_text(
        f'[package]\nname="{name}"\nkind="library"\n'
        f'[native]\nsource="bridge.h"\nunits=["{adapter}"]\n'
        + ('defines={DBPROBE_BASELINE=1}\n' if report is not None else ''), encoding="utf8")
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write(f'\n[dependencies]\n{name}={{path="../{name}"}}\n')
    (app / "src/addapp/main.meo").write_text(
        'module addapp;\nimport std.console { print };\n'
        f'import {name} {{ verify }};\nvoid main() {{ print(verify()); }}\n', encoding="utf8")
    (app / "src/addapp_test").mkdir()
    (app / "src/addapp_test/test.meo").write_text(
        f'module addapp_test;\nimport {name} {{ verify }};\n'
        f'public bool test_provider() {{ return verify() == {expected}; }}\n', encoding="utf8")
    run(compiler, "check")
    diagnostics = open_diagnostics(compiler, app, env)
    if diagnostics:
        raise RuntimeError(diagnostics)
    run(compiler, "build", trace=report is not None)
    if report is not None:
        exe = app / "build" / ("addapp" + compiler.suffix)
        source = (package / adapter).read_text(encoding="utf8")
        symbols = set(re.findall(r"^    LOAD\((\w+),", source, re.MULTILINE))
        if not MAC:
            symbols.discard("config")
        report.update(platform=sys.platform, compiler_sha256=hashlib.sha256(compiler.read_bytes()).hexdigest(),
                      exe_bytes=exe.stat().st_size, exe_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(),
                      c_lines=len(source.splitlines()), header_lines=1,
                      memory_counters="SQLITE_CONFIG_MEMSTATUS=1" if MAC else "provider default",
                      sqlite_symbols=["sqlite3_" + symbol for symbol in sorted(symbols)])
        scalar = run(compiler, "run", case="scalar")
        if scalar != ["42"]:
            raise RuntimeError(("scalar query", scalar))
        report["scalar"].update(result=42, failed_prepare_outputs=0)
    release = run(compiler, "run", case="copies" if report is not None else None)
    if report is not None and report["scalar"]["version"] != report["copies"]["version"]:
        raise RuntimeError("SQLite provider changed during measurement")
    run(compiler, "build", "--debug")
    debug = run(app / "build/debug" / ("addapp" + compiler.suffix))
    if release != [str(expected)] or debug != release:
        raise RuntimeError((adapter, "provider result", expected, release, debug))
    tests = run(compiler, "test")
    if tests != ["PASS addapp_test::test_provider", "PASS addapp_test", "meo test: 1 passed, 0 failed"]:
        raise RuntimeError((adapter, "test output", tests))
    api.write_text(code.replace("public int64 verify", 'export "C" int64 verify'), encoding="utf8")
    bundle = Path(run(compiler, "build", cwd=package)[-1])
    library = bundle / (f"{name}.dll" if os.name == "nt" else
                        f"lib{name}.dylib" if MAC else f"lib{name}.so")
    if (not bundle.parent.samefile(package / "build") or not library.stat().st_size or
            "_verify" not in (bundle / f"{name}.h").read_text(encoding="utf8")):
        raise RuntimeError((adapter, "bad library bundle", bundle))
    print(f"PASS system runtime {adapter} result {expected}, check, LSP, release, "
          f"debug, test and {library.name}", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", type=Path, help="Measure SQLite scalar and copy cases separately")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    report = {} if args.report else None
    with tempfile.TemporaryDirectory(prefix="meo system providers ") as directory:
        work = Path(directory).resolve()
        exercise(compiler, work, "dbprobe", "native_sqlite_lifetime.c",
                 "int sqlite_lifetime(void);", SQLITE, 0, report)
        if MAC:
            exercise(compiler, work, "zipprobe", "native_system_zlib.c",
                     "long system_zlib(const uint8_t *, unsigned long, uint8_t *, unsigned long);",
                     ZLIB, 891568578)
    if args.report:
        args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
