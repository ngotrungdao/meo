"""Exercise type headers and prebuilt provider boundaries in real projects."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import json
import os
import subprocess
import tempfile

from tests.interop.projects.native_project_tests import MAC, PREBUILT, indexed_archive, project_files, published, put


def exercise(compiler, root, env, baseline, prebuilt_only=False):
    commands = []

    def check(app, *args, reject=()):
        before = published(app)
        result = subprocess.run([compiler, *args], cwd=app, env=env, timeout=120,
                                capture_output=True, text=True, encoding="utf8")
        commands.append(dict(args=args, status=result.returncode, output=result.stdout.strip(),
                             error=result.stderr.strip().replace(str(root), "<root>")))
        if result.returncode != int(bool(reject)) or any(x not in result.stderr for x in reject):
            raise RuntimeError((args, reject, result))
        if reject and published(app) != before:
            raise RuntimeError("rejection changed published output")
        if args == ("run",) and result.stdout.strip() != "9":
            raise RuntimeError(result)

    if not baseline:
        check_prebuilt(compiler, root, env, check)
    if not prebuilt_only:
        check_types(compiler, root, env, check, baseline)
    return commands


def check_types(compiler, root, env, check, baseline):
    app, _ = project_files(compiler, root / "types", "unit", False, env)
    # Establish a real previous output and its package lock before rejection.
    check(app, "build")
    source = app / "src/addapp/main.meo"
    manifest = app / "meo.toml"
    base = manifest.read_text().split("[native]")[0] + '[native]\nsource="bridge.h"\nunits=["add.c"]\n'
    for tag, meo, decl, header, definition, call in [
        ("opaque", 'struct Handle;', 'c_int measure(c_in Handle? v_p);',
         'struct Handle;\nint measure(const struct Handle *);',
         'int measure(const struct Handle *p) { return p ? 0 : 9; }', 'print(measure(null));'),
        ("complete", 'struct Point { c_int v_x as "x"; }', 'c_int measure(c_in Point v_p);',
         'struct Point { int x; };\nint measure(const struct Point *);',
         'int measure(const struct Point *p) { return p->x; }',
         'Point v_p = Point(9); print(measure(v_p));'),
    ]:
        put(source, 'module addapp;\nimport std.console { print };\nextern "C" ' + meo +
            '\nextern "C" ' + decl + '\nvoid main() { unsafe { ' + call + ' } }\n')
        put(app / "add.h", "#ifndef ADD_H\n#define ADD_H\n" + header + "\n#endif\n")
        put(app / "bridge.h", header + "\n")
        put(app / "add.c", '#include "add.h"\n' + definition + "\n")
        put(manifest, base)
        check(app, "check")
        check(app, "build", reject=("--c-header",))
        if baseline:
            continue
        # The implementation deliberately omits the contract include.
        put(app / "bridge.h", "/* Separate adapter implementation. */\n")
        put(app / "add.c", definition + "\n")
        put(manifest, base + 'headers=["add.h"]\n')
        check(app, "check")
        check(app, "run")
        put(app / "add.c", '#include "add.h"\n' + definition + "\n")
        check(app, "build", "--debug")
        if tag == "complete":
            put(app / "add.h", header.replace("int x;", "double x;") + "\n")
            check(app, "build", reject=("__meo_",))
            # The inline adapter needs a complete record before its body.
            put(app / "add.h", "struct Point { int x; };\n")
            put(app / "bridge.h", "static " + definition + "\n")
            put(manifest, base.split('source=')[0] +
                'sources=["bridge.h"]\nheaders=["add.h"]\n')
            check(app, "run")
            put(app / "bridge.h", "/* Separate adapter implementation. */\n")
            put(manifest, base + 'headers=["add.h"]\n')
        put(app / "add.h", header.replace("int measure", "double measure") + "\n")
        check(app, "build", reject=("measure", "add.h:", "conflicting types"))
        put(manifest, base + 'headers=["add.h"]\nlibraries=["dummy.a"]\n')
        check(app, "build", reject=("requires native.linked_symbols",))


def check_prebuilt(compiler, root, env, check):
    app, _ = project_files(compiler, root / "prebuilt", "prebuilt", False, env)
    lib = app / PREBUILT
    original = lib.read_bytes()
    check(app, "run")
    # Change only the CPU in a target-built object, preserving the ar index.
    if MAC:
        assert original[:4] == bytes.fromhex("cffaedfe")
        incompatible = original[:4] + bytes.fromhex("07000001") + original[8:]
    else:
        obj = (app / "add.o").read_bytes()
        offset, wrong = (0, b"\x4c\x01") if os.name == "nt" else (18, b"\xb7\x00")
        assert obj[offset:offset + 2] != wrong
        incompatible = indexed_archive([obj[:offset] + wrong + obj[offset+2:]], [(b"simple_add", 0)])
    lib.write_bytes(incompatible)
    check(app, "build", reject=("native library", "incompatible"))
    assert b"simple_add" in original
    lib.write_bytes(original.replace(b"simple_add", b"unused_add"))
    check(app, "build", reject=("simple_add", "provides"))
    lib.write_bytes(original)
    put(app / "add.h", "double simple_add(double, double);\n")
    check(app, "build", reject=("conflicting types", "add.h:", "main.meo:3:18"))
    put(app / "add.h", "int simple_add(int, int);\n")
    check(app, "run")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--baseline", action="store_true")
    group.add_argument("--prebuilt-only", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    env = dict(os.environ)
    env.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="meo binding ") as directory:
        log = exercise(args.compiler.resolve(strict=True), Path(directory).resolve(), env, args.baseline, args.prebuilt_only)
    if args.report:
        args.report.write_text(json.dumps(log, indent=2) + "\n", encoding="utf8")
    print("PASS", "original type-header restriction" if args.baseline else
          "prebuilt target, symbol, prototype and repair" if args.prebuilt_only else
          "source type headers, prebuilt target, symbol, prototype and repair")


if __name__ == "__main__":
    main()
