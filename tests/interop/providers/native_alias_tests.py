"""Check C spelling, type identity and package selection through real Meo projects."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import os
import tempfile

from tests.interop.projects.native_delivery_tests import run
from tests.interop.projects.native_project_tests import make_provider, project_files, published, put

HEADER = """#ifndef VENDOR_H
#define VENDOR_H
typedef struct { int x; } Base;
typedef Base VendorPoint;
struct Pair { VendorPoint first; int y; };
typedef struct Handle Handle;
struct Pair vendor_translate(struct Pair, const VendorPoint *);
int vendor_null(const Handle *);
#endif
"""
SOURCE = """module addapp;
import std.console { print };
extern "C" struct Point as "VendorPoint" { c_int xValue as "x"; }
extern "C" struct Local as "struct Pair" { Point firstValue as "first"; c_int yValue as "y"; }
extern "C" struct Token as "Handle";
extern "C" Local movePair(Local pairValue, c_in Point deltaValue) as "vendor_translate";
extern "C" c_int empty(c_in Token? p) as "vendor_null";
void main() {
    Point deltaValue = Point(4);
    Local pairValue = Local(Point(5), 2);
    unsafe {
        Local outValue = movePair(pairValue, deltaValue);
        print(outValue.firstValue.xValue); print(outValue.yValue); print(empty(null));
    }
}
"""
BODY = """struct Pair vendor_translate(struct Pair p, const VendorPoint *delta) {
    p.first.x += delta->x;
    return p;
}
int vendor_null(const Handle *h) { return h == 0; }
"""


def records(compiler, work):
    app, _ = project_files(compiler, work / "records", "unit", False, dict(os.environ))
    manifest = app / "meo.toml"
    put(manifest, manifest.read_text().split("[native]")[0] +
        '[native]\nsource="bridge.h"\nheaders=["add.h"]\nunits=["add.c","unused.c"]\n'
        '[native.select]\n"add.c"=["vendor_translate"]\n"unused.c"=["vendor_unused"]\n')
    put(app / "bridge.h", "/* Functions are defined by the selected C unit. */\n")
    source = app / "src/addapp/main.meo"
    # Leave an unreachable binding with an absent C unit.
    program = SOURCE.replace("void main()", 'extern "C" void discard() as "vendor_unused";\nvoid main()')
    put(source, program)
    header = app / "add.h"
    put(header, HEADER)
    put(app / "add.c", BODY)
    run(compiler, "check", cwd=app)
    run(compiler, "build", cwd=app)
    if run(compiler, "run", cwd=app).splitlines() != ["9", "2", "1"]:
        raise RuntimeError("record round trip")
    run(compiler, "build", "--debug", cwd=app)
    saved = published(app)
    for before, after, error in [
        ('"VendorPoint"', '"Bad*"', "C alias must"),
        ('"struct Pair"', '"struct "', "C alias must"),
        ('"Handle"', '"VendorPoint"', "duplicate C typedef"),
        ('"vendor_null"', '"vendor_translate"', "conflicting external declarations"),
        ('"vendor_null"', '"VendorPoint"', "conflicts with a C typedef"),
        ('"vendor_null"', '"9x"', "C alias must"),
        ('"vendor_null"', '"main"', "cannot be external"),
        ("c_in Token?", "Token", "cannot be passed by value"),
    ]:
        put(source, program.replace(before, after))
        for command in ("check", "build"):
            run(compiler, command, cwd=app, error=error)
        if published(app) != saved:
            raise RuntimeError("invalid binding changed prior build")
    put(source, program.replace("void main()", 'extern "C" struct Duplicate as "Base" { c_int xValue as "x"; }\nvoid main()'))
    run(compiler, "build", cwd=app, error="duplicate C record identity")
    if published(app) != saved:
        raise RuntimeError("synonymous typedef replaced prior output")
    put(source, program)
    for before, after in [
        ("int x;", "unsigned int x;"),
        ("typedef struct {", "typedef union {"),
        ("typedef Base VendorPoint;", "typedef struct Missing VendorPoint;"),
        ("typedef Base VendorPoint;", "#define VendorPoint Base"),
        ("const VendorPoint *", "VendorPoint *"),
    ]:
        put(header, HEADER.replace(before, after))
        diagnostic = ("C record alias must not be a macro" if after.startswith("#define")
                      else "vendor_translate" if before.startswith("const ")
                      else "C header signature validation failed")
        run(compiler, "build", cwd=app, error=diagnostic)
        if published(app) != saved:
            raise RuntimeError("header drift changed prior build")
    put(header, HEADER)
    if run(compiler, "run", cwd=app).splitlines() != ["9", "2", "1"]:
        raise RuntimeError("repaired bindings")
    print("PASS tag, anonymous typedef chain, nested value, opaque borrow, C selection and rollback", flush=True)


def linked_record(compiler, work):
    env = dict(os.environ)
    app, _ = project_files(compiler, work / "linked", "prebuilt", False, env)
    header = "typedef struct { int x; } Coordinate;\nCoordinate simple_add(Coordinate, int);\n"
    body = "Coordinate simple_add(Coordinate p, int n) { p.x += n; return p; }\n"
    make_provider(compiler, app, env, header, body)
    path = app / "src/addapp/main.meo"
    put(path, """module addapp;
import std.console { print };
extern "C" struct Point as "Coordinate" { c_int xValue as "x"; }
extern "C" Point shift(Point p, c_int nValue) as "simple_add";
void main() { unsafe { Point outValue = shift(Point(4), 5); print(outValue.xValue); } }
""")
    if run(compiler, "run", cwd=app) != "9":
        raise RuntimeError("linked typedef result")
    saved = published(app)
    put(app / "add.h", header.replace("Coordinate simple_add", "int simple_add"))
    run(compiler, "build", cwd=app, error="main.meo:4:")
    if published(app) != saved:
        raise RuntimeError("linked signature rejection replaced prior output")
    print("PASS linked typedef and original alias location", flush=True)


def packages(compiler, work):
    for kind in ("inline", "prebuilt", "mixed"):
        app, pkg = project_files(compiler, work / kind, kind, True, dict(os.environ))
        path = pkg / "src/adder/main.meo"
        text = path.read_text().replace("simple_add(", "localSum(").replace(');', ') as "simple_add";', 1)
        put(path, text)
        if run(compiler, "run", cwd=app) != "9":
            raise RuntimeError(kind)
        if kind == "inline":
            previous = published(app)
            put(pkg / "inline.h", "#define simple_add redirected\nstatic int redirected(int a,int b){return 0;}\n")
            run(compiler, "build", cwd=app, error="C function alias must not be a macro")
            if previous != published(app):
                raise RuntimeError("macro redirection replaced prior build")
    saved = published(app)
    caller = app / "src/addapp/main.meo"
    original = caller.read_text()
    for params, error in [("c_int aValue, c_int bValue", "ambiguous C symbol"), ("", "conflicting external")]:
        put(caller, original.replace("void main()", f'extern "C" c_int second({params}) as "simple_add";\nvoid main()'))
        run(compiler, "build", cwd=app, error=error)
        if saved != published(app):
            raise RuntimeError("collision replaced prior build")
    print("PASS alias across inline, archive/dylib and mixed providers, cross-package rejection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    binary = parser.parse_args().compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo C aliases ") as folder:
        records(binary, Path(folder))
        linked_record(binary, Path(folder))
        packages(binary, Path(folder))
