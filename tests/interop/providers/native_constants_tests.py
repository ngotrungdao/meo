"""Offline numeric review, generated C assertions and a real Meo consumer."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import sys
import tempfile

from tests.interop.projects.native_delivery_tests import TOOL, approve_scalars, example, published, put, run


HEADER = """#ifndef ADD_H
#define ADD_H
#include <settings.h>
enum Mode { LOW = -3, HIGH = POSITION, NEXT };
enum { READ_BIT = 1, WRITE_BIT = 2 };
#define MASK ((1u << POSITION) | READ_BIT)
#define WORD (~0UL)
#define TOP (1ULL << 63)
#define SMALL ((signed char)-7)
#define BIAS (5u)
#define VARIABLE(x) ((x)+1)
#define FRACTION (0.5)
int simple_add(int, int);
#endif
"""
NAMES = ["LOW", "HIGH", "NEXT", "READ_BIT", "WRITE_BIT", "MASK", "WORD", "TOP", "SMALL", "BIAS"]


def check(compiler, work):
    root = work / "packages"
    app, pkg = example(compiler, root, "unit")

    def tool(*args, error=None):
        return run(sys.executable, "-B", TOOL, "--compiler", compiler, "--root", root,
                   *args, cwd=work, error=error)

    (pkg / "private").mkdir()
    put(pkg / "private/settings.h", "#define POSITION (FEATURE + 1)\n")
    manifest = pkg / "meo.toml"
    put(manifest, manifest.read_text() + 'include_dirs=["private"]\ndefines={FEATURE=2}\n')
    header, report, checks = pkg / "add.h", work / "report.json", pkg / "constants.h"
    put(header, HEADER)
    put(pkg / "VERSION", "1.0\n")
    inspect = ("inspect", "adder/add.h", report, "--provider-version-file", "adder/VERSION", "--constants")
    verify = ("verify-constants", "adder/add.h", report, "--assertions", checks)
    tool(*inspect, *NAMES)
    original = report.read_bytes()
    data = json.loads(original)
    constants = data["constants"]
    word = 32 if os.name == "nt" else 64
    for name, number, bits, signed in [
        ("LOW", -3, 32, True), ("HIGH", 3, 32, True), ("NEXT", 4, 32, True),
        ("READ_BIT", 1, 32, True), ("WRITE_BIT", 2, 32, True),
        ("MASK", 9, 32, False), ("WORD", (1 << word) - 1, word, False),
        ("TOP", 1 << 63, 64, False), ("SMALL", -7, 8, True), ("BIAS", 5, 32, False)
    ]:
        kind = "enumerator" if name in NAMES[:5] else "macro"
        if constants[name] != dict(value=number, width=bits, signed=signed, kind=kind):
            raise RuntimeError((name, constants[name]))
    tool(*verify)
    prior = checks.read_bytes()
    fragment = work / "finals.meo"
    tool("verify-constants", "adder/add.h", report, "--finals", fragment)
    from tests.interop.bindings.native_author_tests import require
    from native_contracts import final_declarations
    require(fragment.read_text() == final_declarations(constants), "verified final declarations differ")
    run(compiler, "create", "cli", "measured", cwd=work)
    project = work / "measured"
    put(project / "src/measured/main.meo", "module measured;\nimport std.console { print };\n" +
        fragment.read_text() + "void main() { print(HIGH); }\n")
    if run(compiler, "run", cwd=project) != "3":
        raise RuntimeError("generated constant read failed")
    for names, error in [(("VARIABLE",), "function-like"), (("FRACTION",), "FRACTION"),
                         (("READ_BIT", "READ_BIT"), "duplicate"), (("X;Y",), "invalid constant")]:
        tool(*inspect, *names, error=error)
        if report.read_bytes() != original:
            raise RuntimeError("failed constant inspection replaced the previous report")

    author, bindings = work / "author.json", work / "bindings.meo"
    approve_scalars(tool, report, author)
    generate = ("generate", "adder/add.h", bindings, "--review", author)
    tool(*generate)
    put(pkg / "add.c", '''#include "add.h"
#include "constants.h"
int simple_add(int mode, int mask) {
    return mode == LOW && mask == (READ_BIT | WRITE_BIT) ? MASK + NEXT : 0;
}
''')
    put(pkg / "src/adder/main.meo", "module adder;\n" + bindings.read_text() + f'''
enum Mode : int64 {{ Low = {constants["LOW"]["value"]}, High = {constants["HIGH"]["value"]} }}
flags Access : uint32 {{ Read = {constants["READ_BIT"]["value"]}, Write = {constants["WRITE_BIT"]["value"]} }}
public int64 sum() {{ unsafe {{
    Access flagsValue = Access.Read | Access.Write;
    return simple_add(Mode.Low.toInt64(), flagsValue.toInt64());
}} }}
''')
    run(compiler, "build", cwd=app)
    if run(compiler, "run", cwd=app) != "13":
        raise RuntimeError("integer alias, enum and flag round trip failed")
    before = published(app)
    for change, reason in [("5ULL", "width"), ("5", "signed"), ("6u", "value")]:
        put(header, HEADER.replace("(5u)", f"({change})"))
        tool(*verify, error=f"BIAS {reason}")
        tool(*generate, error="changed")
        run(compiler, "build", cwd=app, error="BIAS")
        if checks.read_bytes() != prior or published(app) != before:
            raise RuntimeError(f"{reason} drift replaced prior checks or output")
    put(header, HEADER)
    put(report, json.dumps(dict(data, target="wrong-target")))
    tool(*verify, error="target changed")
    print(f"PASS {data['target']} enumerators, flags, integer macros, C assertions and rollback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="native constants ") as directory:
        check(args.compiler.resolve(strict=True), Path(directory).resolve())
