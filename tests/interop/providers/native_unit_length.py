"""Build four independent units. Measure a 384-input Clang plan without compiling it."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]

import argparse
import json
import os
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
COUNT = 384


def invoke(*args, cwd, env):
    result = subprocess.run(args, cwd=cwd, env=env, capture_output=True, timeout=120)
    if result.returncode:
        raise RuntimeError((args[0], result.stdout[:300], result.stderr[:1500]))
    return result


def windows_plan(work, clang, unit, env):
    driver = ROOT / "driver"
    probe = work / "measure.exe"
    obj = work / "input.o"
    obj.touch()
    sysroot = clang.parents[2] / "mingw"
    linker = clang.parent / "ld.lld.exe"
    invoke(clang, "--no-default-config", "--target=x86_64-w64-windows-gnu",
           f"--sysroot={sysroot}", f"--ld-path={linker}", "-rtlib=libgcc", "-static",
           "-std=c99", "-municode", "-I", ROOT / "compiler/include",
           ROOT / "tests/platform/windows/providers/windows_unit_length_probe.c",
           driver / "toolchain/clang_windows.c", driver / "native/archive/native_archive.c",
           "-ladvapi32", "-lntdll", "-o", probe, cwd=work, env=env)
    result = invoke(probe, obj, unit, cwd=work, env=dict(
        env, MEO_TEST_CLANG=str(clang), MEO_TEST_LINKER=str(linker), MEO_TEST_SYSROOT=str(sysroot)))
    direct, actual, size = map(int, result.stdout.split())
    if not (direct > 32768 and 0 < actual <= 32767 and size):
        raise RuntimeError(result.stdout)
    return result.stderr, dict(direct_utf16_units=direct, command_utf16_units=actual,
                               response_bytes=size)


def posix_plan(work, clang, unit, env):
    # The real build's argv includes target and host flags. Substitute the
    # already removed staging files and repeat only the unit triple.
    args = os.fsdecode((work / "argv").read_bytes()).split("\0")[:-1]
    start = args.index("-x")
    if args[start:start + 12:3] != ["-x"] * 4 or args[start + 1:start + 12:3] != ["c"] * 4:
        raise RuntimeError(args)
    source = work / "input.c"
    source.touch()
    pos = args.index("-o") + 2
    args[pos] = str(source)
    args[start:start + 12] = ["-x", "c", str(unit)] * COUNT
    command = [clang, "-ccc-print-phases", *args]
    result = invoke(*command, cwd=work, env=env)
    return result.stderr, dict(argv_bytes=sum(len(os.fsencode(arg)) + 1 for arg in command),
                               arg_max=os.sysconf("SC_ARG_MAX"))


def exercise(compiler, work):
    clang = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    temp = work / "staging café"
    temp.mkdir()
    env = dict(os.environ, TEMP=str(temp), TMP=str(temp), TMPDIR=str(temp))
    env.pop("MEO_CLANG", None)
    app = work / "units"
    invoke(compiler, "create", "cli", app.name, cwd=work, env=env)
    with (app / "meo.toml").open("a", encoding="utf8") as manifest:
        manifest.write('\n[native]\nsource="api.h"\nunits=["a.c","b.c","c.c","d.c"]\n')
    (app / "api.h").write_text("int a(void);\n", encoding="utf8")
    for name, peer in zip("abc", "bcd"):
        body = f"int {peer}(void); int {name}(void) {{ return {peer}()+1; }}\n"
        (app / f"{name}.c").write_text(body, encoding="utf8")
    (app / "d.c").write_text("int d(void) { return 6; }\n", encoding="utf8")
    (app / "src/units/main.meo").write_text(
        'module units;\nimport std.console { print };\nextern "C" c_int a();\n'
        'void main() { unsafe { print(a()); } }\n', encoding="utf8")
    if os.name != "nt":
        recorder = work / "record-clang"
        recorder.write_text('#!/bin/sh\nprintf "%s\\0" "$@" > "$CAPTURE"\nexec "$REAL" "$@"\n')
        recorder.chmod(0o700)
        env.update(MEO_CLANG=str(recorder), CAPTURE=str(work / "argv"), REAL=str(clang))
    invoke(compiler, "build", cwd=app, env=env)
    if invoke(compiler, "run", cwd=app, env=env).stdout.splitlines() != [b"9"]:
        raise RuntimeError("four-unit consumer did not print 9")

    unit = work / ("café with spaces " + "x" * 64 + "unit152.c")
    unit.touch()
    plan = windows_plan if os.name == "nt" else posix_plan
    phases, metrics = plan(work, clang, unit, env)
    parsed = sum(b"input," in line and b"unit152.c" in line for line in phases.splitlines())
    if parsed != COUNT or any(temp.iterdir()):
        raise RuntimeError((parsed, phases[:600], list(temp.iterdir())))
    return dict(host=sys.platform, compiled_units=4, dry_run_inputs=parsed, **metrics)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo unit length ") as folder:
        report = exercise(args.compiler.resolve(strict=True), Path(folder).resolve())
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf8")
    print("PASS", report)
