"""Installed consumer and independent GNU/BSD archive controls, no large files."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time

from tests.interop.providers.native_analysis_tests import _snapshot, open_diagnostics
from tests.interop.projects.native_archive_project_tests import archives
from tests.interop.projects.native_delivery_tests import run
from tests.interop.projects.native_project_tests import EXTERN, MAC, digest, indexed_archive, project_files, published, put
from tests.interop.projects.native_thin_fixture import thin_archive
from tests.stdlib.packages.package_independence_tests import consume, package


def header(label, n):
    return f"{label:<16}{0:<12}{0:<6}{0:<6}{644:<8}{n:<10}\x60\n".encode()


def record(label, data):
    return header(label, len(data)) + data + b"\n" * (len(data) % 2)


def wide(objects, symbols, bsd=False):
    def pack(offsets):
        strings = bytearray()
        index = bytearray()
        for symbol, pos in zip(symbols, offsets):
            if bsd:
                index.extend(struct.pack("<QQ", len(strings), pos))
            else:
                index.extend(struct.pack(">Q", pos))
            strings.extend(symbol + b"\0")
        if bsd:
            body = (b"__.SYMDEF_64".ljust(12, b"\0") + struct.pack("<Q", len(index)) +
                    index + struct.pack("<Q", len(strings)) + strings)
            return record("#1/12", body + b"\0" * (-len(body) % 8))
        return record("/SYM64/", struct.pack(">Q", len(symbols)) + index + strings)
    cursor = 8 + len(pack([0] * len(objects)))
    offsets, members = [], []
    for i, data in enumerate(objects):
        offsets.append(cursor)
        member = (record("#1/12", f"o{i}.o".encode().ljust(12, b"\0") + data)
                  if bsd else record(f"o{i}.o/", data))
        members.append(member)
        cursor += len(member)
    return b"!<arch>\n" + pack(offsets) + b"".join(members), offsets


def references(entries, symbols, offsets):
    names = record("//", entries[0][0].encode() + b"/\n")
    strings = b"".join(sym + b"\0" for sym in symbols)
    first = 8 + 60 + 4 * (1 + len(entries)) + len(strings) + len(strings) % 2 + len(names)
    table = struct.pack(">I", len(entries)) + b"".join(
        struct.pack(">I", first + 60 * i) for i in range(len(entries)))
    return b"!<thin>\n" + record("/", table + strings) + names + b"".join(
        header(f"/0:{offset}", len(data)) for offset, (_, data) in zip(offsets, entries))


def measure_run(compiler, app, env, stage):
    """Peak driver RSS and sampled named temporary files for a single run."""
    peak_disk = 0
    started = time.perf_counter()
    with tempfile.TemporaryFile() as stdout, tempfile.TemporaryFile() as stderr, subprocess.Popen(
            [compiler, "run"], cwd=app, env=env, stdout=stdout, stderr=stderr) as process:
        try:
            while True:
                if os.name == "nt":
                    if process.poll() is not None:
                        import ctypes as c
                        counters = (c.c_size_t * 10)()
                        size = c.sizeof(counters)
                        if not c.windll.psapi.GetProcessMemoryInfo(c.c_void_p(int(process._handle)),
                                                                  counters, size):
                            raise c.WinError()
                        # PROCESS_MEMORY_COUNTERS begins with two DWORDs.
                        peak = counters[1]
                        break
                else:
                    pid, status, usage = os.wait4(process.pid, os.WNOHANG)
                    if pid:
                        process.returncode = os.waitstatus_to_exitcode(status)
                        peak = usage.ru_maxrss * (1 if MAC else 1024)
                        break
                sampled = 0
                for directory, _, files in os.walk(stage):
                    for name in files:
                        try:
                            sampled += (Path(directory) / name).stat().st_size
                        except (FileNotFoundError, PermissionError):
                            pass  # A temporary file may already be closed.
                peak_disk = max(peak_disk, sampled)
                if time.perf_counter() - started > 120:
                    raise TimeoutError("archive project run")
                time.sleep(0.02)
        finally:
            if process.returncode is None:
                process.kill()
                process.wait()
        stdout.seek(0)
        stderr.seek(0)
        if process.returncode:
            raise RuntimeError(stderr.read().decode("utf8", "replace"))
        return dict(output=stdout.read().decode("utf8").strip(), peak_rss=peak,
                    sampled_temp_bytes=peak_disk, ms=round((time.perf_counter() - started) * 1000, 2))


def exercise(compiler, work, baseline=False):
    env = dict(os.environ)
    env.pop("MEO_CLANG", None)
    stage = work / "stage"
    stage.mkdir()
    env.update(TEMP=str(stage), TMP=str(stage), TMPDIR=str(stage))
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    app, pkg = project_files(compiler, work / "original", "unit", True, env)
    top, leaf = archives(compiler, cc, pkg, env)
    put(pkg / "meo.toml", '[package]\nname="adder"\nkind="library"\n[native]\n'
        'headers=["add.h"]\nlibraries=["top.a","leaf.a"]\n')
    put(pkg / "add.h", "int archive_add(int,int);\n")
    put(pkg / "src/adder/main.meo", "module adder;\n" + EXTERN.replace("simple_add", "archive_add") +
        'public int64 sum() { unsafe { return archive_add(4,5); } }\n')
    package(app.parent, "bridge", 'import adder; export "C" int64 total() { return adder.sum(); }', ["adder"])
    names = [b"archive_add", b"unused"]
    symbols = [b"_" + s if MAC else s for s in names]
    objs = [(pkg / (s.decode() + ".o")).read_bytes() for s in names]
    paths = ["member \u03c0/selected.o", "member \u03c0/unused.o"]
    (pkg / "member \u03c0").mkdir()
    for name, obj in zip(paths, objs):
        (pkg / name).write_bytes(obj)
    plain = top.read_bytes()
    thin = thin_archive(list(zip(paths, objs)), symbols=symbols)
    gnu, offsets = wide(objs, symbols)
    bsd, _ = wide(objs, symbols, True)
    nested = indexed_archive([gnu], [(sym, 0) for sym in symbols])
    ref = references([("inner.a", o) for o in objs], symbols, offsets)
    (pkg / "inner.a").write_bytes(gnu)
    top.write_bytes(thin)
    root = app.parent.rename(work / "relocated")
    app, pkg = root / app.name, root / pkg.name
    top, bridge = pkg / top.name, root / "bridge"
    output = {"host": sys.platform, "compiler": digest(compiler), "inputs": {}, "cases": {}, "rejected": []}
    member = pkg / paths[0]
    member.unlink()
    try:
        before = _snapshot(root)
        quiet = dict(env, MEO_CLANG=str(work / "missing"))
        message = run(compiler, "check", cwd=app, env=quiet)
        problems = open_diagnostics(compiler, app, quiet)
        after = _snapshot(root)
        if message or problems or before != after:
            changed = [str(k) for k in before.keys() | after.keys() if before.get(k) != after.get(k)]
            raise RuntimeError(("analysis needed native inputs or changed files", message, problems, changed))
    finally:
        member.write_bytes(objs[0])

    def success(label, data):
        top.write_bytes(data)
        result = measure_run(compiler, app, env, stage)
        if result["output"] != "10" or any(stage.iterdir()):
            raise RuntimeError((label, result, list(stage.iterdir())))
        output["inputs"][label] = digest(top)
        output["cases"][label] = dict(result, published=published(app))
        print("PASS", label, flush=True)

    success("ordinary", plain)
    if baseline:
        return output
    for label, data in (("thin", thin), ("wide GNU", gnu), ("wide BSD", bsd),
                        ("embedded", nested), ("reference", ref)):
        success(label, data)
    if MAC:
        actual = pkg / "apple.a"
        run("/usr/bin/xcrun", "libtool", "-static", "-toc64", "archive_add.o", "unused.o",
            "-o", actual, cwd=pkg, env=env)
        if b"__.SYMDEF_64" not in actual.read_bytes()[:128]:
            raise RuntimeError("expected Apple's real 64-bit index")
        success("Apple toc64", actual.read_bytes())
    elif sys.platform == "linux" and shutil.which("ar"):
        run("ar", "rcs", "ordinary.a", "archive_add.o", "unused.o", cwd=pkg, env=env)
        run("ar", "rcsT", "gnu.a", "ordinary.a", cwd=pkg, env=env)
        success("GNU nested offsets", (pkg / "gnu.a").read_bytes())
    run(compiler, "update", cwd=app, env=env)
    source, generated = work / "standalone.meo", work / "standalone.c"
    put(source, EXTERN.replace("simple_add", "archive_add") +
        "void main() { unsafe { archive_add(4, 5); } }\n")
    raw = ["--c-header", pkg / "add.h", "--native-lib", top, "--native-lib", pkg / "leaf.a"]
    top.write_bytes(thin)
    run(compiler, "--emit-c", *raw, source, generated, cwd=work, env=env)
    original_c = digest(generated)
    member.unlink()
    try:
        run(compiler, "--emit-c", *raw, source, generated, cwd=work, env=env, error="thin archive")
        if digest(generated) != original_c:
            raise RuntimeError("standalone rejection replaced generated C")
    finally:
        member.write_bytes(objs[0])
    run(compiler, *raw, source, cwd=work, env=env)
    print("PASS standalone library, emission and rollback", flush=True)
    top.write_bytes(ref)
    product = Path(run(compiler, "build", "--debug", "--locked", "--offline", cwd=app, env=env))
    if run(product, cwd=root, env=env) != "10":
        raise RuntimeError("debug mismatch")
    product = Path(run(compiler, "build", cwd=bridge, env=env))
    consume(work, compiler, cc, product, expected=10)
    saved = published(app)

    def reject(label, data):
        top.write_bytes(data)
        run(compiler, "build", cwd=app, env=env, error="preserved")
        if published(app) != saved or any(stage.iterdir()):
            raise RuntimeError(("rollback", label))
        output["rejected"].append(label)

    for bad in (2**32 - 1, 2**32, 2**32 + 1, 2**64 - 1):
        reject(str(bad), gnu[:76] + struct.pack(">Q", bad) + gnu[84:])
    reject("inner index", nested.replace(symbols[1] + b"\0", b"z" * len(symbols[1]) + b"\0", 1))
    reject("wrong inner offset", references([("inner.a", o) for o in objs], symbols,
                                              [offsets[0] + 1, offsets[1]]))
    reject("outside", thin.replace(b"member", b"../bad"))
    reject("duplicate", thin_archive([(paths[0], objs[0])] * 2, symbols=symbols))
    cycle = thin_archive([("top.a", bytes(32))], symbols=[symbols[0]])
    reject("cycle", thin_archive([("top.a", bytes(len(cycle)))], symbols=[symbols[0]]))
    deep = nested
    for _ in range(16):
        deep = indexed_archive([deep], [(s, 0) for s in symbols])
    reject("depth", deep)
    member.unlink()
    reject("missing", thin)
    member.write_bytes(objs[0])
    alias = pkg / "alias.o"
    os.link(member, alias)
    reject("hardlink", thin)
    alias.unlink()
    if os.name != "nt":
        member.unlink()
        member.symlink_to("../archive_add.o")
        reject("symlink", thin)
        member.unlink()
        member.write_bytes(objs[0])
    success("repair", thin)
    print("PASS debug, C consumer, rejection and rollback", flush=True)
    return output


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--compiler", required=True, type=Path)
    cli.add_argument("--baseline", action="store_true")
    cli.add_argument("--report", type=Path)
    args = cli.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo expanded ") as folder:
        result = exercise(args.compiler.resolve(strict=True), Path(folder).resolve(), args.baseline)
    if args.report:
        put(args.report, json.dumps(result, indent=2, sort_keys=True) + "\n")
