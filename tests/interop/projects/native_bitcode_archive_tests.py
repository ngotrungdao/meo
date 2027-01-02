"""Prepare a mixed, nested thin package and consume only its native files."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
import tests

import argparse
import json
import os
import shutil
import sys
import tempfile
import time

from tests.interop.projects.native_archive_expansion_tests import references, wide
from tests.interop.projects.native_bitcode_project_tests import FLAGS, TARGET, WINDOWS
from tests.interop.projects.native_delivery_tests import ROOT, run
from tests.interop.projects.native_project_tests import MAC, digest, indexed_archive, project_files, put
from tests.support.test_support import build_windows_executable

from tests.interop.projects.native_bitcode_faults import check_faults


def exercise(compiler, root):
    env = dict(os.environ)
    env.pop("MEO_CLANG", None)
    cc = compiler.parent / "llvm/bin" / ("clang" + compiler.suffix)
    app, pkg = project_files(compiler, root / "consumer", "unit", True, env)
    api = root / "api.h"
    exports = ["plus", "simple_add", "sample"]
    put(api, "int plus(int, int);\nint simple_add(int, int);\nfloat sample(float);\n")
    objects = []
    for name, body in zip(exports, ("int plus(int x,int y){return x+y;}",
                                    "int plus(int,int); int simple_add(int x,int y){return plus(x,y);}",
                                    "float sample(float x){return x+x;}")):
        put(root / (name + ".c"), body + "\n")
        flags = [] if name == "plus" else ["-emit-llvm"]
        run(cc, *FLAGS, *flags, name + ".c", "-o", name + ".obj", cwd=root, env=env)
        objects.append((root / (name + ".obj")).read_bytes())
    symbols = [(("_" if MAC else "") + name).encode() for name in exports]
    inner, positions = wide(objects, symbols)
    (root / "inner.a").write_bytes(inner)
    source = root / "outer.a"
    source.write_bytes(references([("inner.a", o) for o in objects], symbols, positions))
    out = root / "prepared"
    cmd = [sys.executable, "-B", ROOT / "scripts/prepare_bitcode.py", "--compiler", compiler,
           "--input", source, "--header", api, "--output", out, "--target", TARGET,
           *(item for name in exports for item in ("--export", name))]
    run(*cmd, cwd=root, env=env, error="mixed input")
    if out.exists():
        raise RuntimeError("unreviewed native member published")
    run(*cmd, "--reviewed-native", cwd=root, env=env)
    result = json.loads((out / "preparation.json").read_bytes())
    if (len(result["external_inputs"]) != 3 or
            any(entry["sha256"] != digest(root / "inner.a") for entry in result["external_inputs"]) or
            result["members"][0]["sha256"] != digest(root / "plus.obj") or
            [m["input_kind"] for m in result["members"]] != ["reviewed-native", "bitcode", "bitcode"]):
        raise RuntimeError(result)
    faults = check_faults(compiler, source, api, exports, out, TARGET, True)
    print("PASS mixed conversion faults", faults, flush=True)
    for name in ("library.a", "api.h"):
        shutil.copyfile(out / name, pkg / name)
    put(pkg / "meo.toml", '[package]\nname="adder"\nkind="library"\n[native]\n'
        'headers=["api.h"]\nlibraries=["library.a"]\n')
    entry = pkg / "src/adder/main.meo"
    put(entry, 'module adder;\nextern "C" c_int simple_add(c_int xValue, c_int yValue);\n'
        'extern "C" float32 sample(float32 xValue);\n'
        'public int64 sum() { unsafe { if (sample(1.5) == 3.0) { return simple_add(4,5); } return 0; } }\n')
    source.unlink()
    (root / "inner.a").unlink()
    run(compiler, "update", cwd=app, env=env)
    if run(compiler, "run", cwd=app, env=env) != "9":
        raise RuntimeError("mixed native delivery changed result")
    client = root / ("caller.exe" if WINDOWS else "caller")
    put(root / "caller.c", '#include "api.h"\nint main(void) { return sample(1.5f)!=3.f || simple_add(4,5)!=9; }\n')
    # Link an identical, already compiled C client twice. Keep conversion,
    # compilation of the control and program execution outside this timing.
    control = root / "control.a"
    for name in [*exports, "caller"]:
        run(cc, *FLAGS, name + ".c", "-o", name + ".o", cwd=root, env=env)
    if MAC:
        run("/usr/bin/ar", "rcs", control, *(s + ".o" for s in exports), cwd=root, env=env)
    else:
        control.write_bytes(indexed_archive([(root / (s + ".o")).read_bytes() for s in exports],
                                            [(s, i) for i, s in enumerate(symbols)]))
    link_ms = {}
    for label, archive in (("control", control), ("prepared", pkg / "library.a")):
        started = time.perf_counter()
        if WINDOWS:
            build_windows_executable(compiler, client, [root / "caller.o", archive], root)
        else:
            run(cc, "caller.o", archive, "-o", client, cwd=root, env=env)
        link_ms[label] = round((time.perf_counter() - started) * 1000, 3)
        run(client, cwd=root)
        client.unlink()
    print("PASS", TARGET, "mixed native, scalar float, C and Meo callers", flush=True)
    return dict(host=TARGET, faults=faults, receipt=result, link_ms=link_ms, control=digest(control))


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--compiler", required=True, type=Path)
    cli.add_argument("--report", type=Path)
    args = cli.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo mixed ") as folder:
        result = exercise(args.compiler.resolve(strict=True), Path(folder).resolve())
    if args.report:
        put(args.report, json.dumps(result, indent=2) + "\n")
