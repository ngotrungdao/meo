"""Offline C package publication and independent Meo consumers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
from copy import deepcopy
import hashlib
import json
import os
import shutil
import sys
import tempfile
import zipfile

from tests.interop.bindings.native_author_tests import HANDLE, TEXT, VALUE, binding, require
from tests.interop.projects.native_delivery_tests import TOOL, put, run
from tests.interop.projects.native_project_tests import published


ROOT = TESTS.parent
SQLITE_SHA3 = "d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214"
HEADER = """#ifndef DEMO_HEADER
#define DEMO_HEADER
int next_value(void);
int evaluations(void);
static inline int double_it(int x) { return x + x; }
#define COMBINE(a,b) ((a) + (a) + (b))
int fill(int ok, int *out);
union Data { int code; double fraction; };
struct Event { int kind; union Data data; };
struct Event sample(int kind);
int unbound(void);
int custom(void *);
int variable(int, ...);
void deep(int ***p);
#endif
"""
PROVIDER = """#include "vendor.h"
static int calls;
int next_value(void) { return ++calls; }
int evaluations(void) { return calls; }
int fill(int ok, int *out) { *out = 42; return ok ? 0 : -1; }
struct Event sample(int kind) {
    struct Event value;
    value.kind = kind;
    if (kind == 1) value.data.code = 42;
    else value.data.fraction = 3.5;
    return value;
}
"""
PUBLIC = """module example;
public int64 verify() {
    unsafe {
        if (combine(nextValue(), nextValue()) != 4 || evaluations() != 2) { return -1; }
        if (twice(21) != 42) { return -2; }
        int64 slotValue = 19;
        if (fill(0, slotValue) != -1 || slotValue != 19) { return -3; }
        if (fill(1, slotValue) != 0 || slotValue != 42) { return -4; }
        slotValue = 23;
        if (sample(0, slotValue) != 0 || slotValue != 23) { return -5; }
        if (sample(1, slotValue) != 1 || slotValue != 42) { return -6; }
        return slotValue;
    }
}
"""


def tree(folder):
    return {p.relative_to(folder).as_posix(): hashlib.sha256(p.read_bytes()).hexdigest()
            for p in folder.rglob("*") if p.is_file()}


class Project:
    def __init__(self, compiler, root, module, header, unit, code):
        self.compiler = compiler
        self.root = root
        self.module = module
        self.pkg = root / module
        self.entry = f"{module}/{header}"
        self.out = root / "published"
        self.report = root / "inspect.json"
        self.approved = root / "approved.json"
        self.author = root / "decisions.json"
        src = self.pkg / "src" / module
        src.mkdir(parents=True)
        put(src / "api.meo", code)
        put(self.pkg / "meo.toml", f'[package]\nname="{module}"\nkind="library"\n'
            f'[native]\nsource="bindings.h"\nheaders=["bindings.h"]\nunits=["bindings.c","{unit}"]\n')

    def tool(self, *args, error=None):
        return run(sys.executable, "-B", TOOL, "--root", self.root, "--compiler", self.compiler,
                   *args, error=error, cwd=self.root)

    def inspect(self, functions, *options):
        self.tool("inspect", self.entry, self.report, "--provider-version-file",
                  self.module + "/VERSION", *options, "--symbols", *functions)
        return json.loads(self.report.read_bytes())

    def review(self, functions, error=None):
        data = json.loads(self.report.read_bytes())
        put(self.author, json.dumps(dict(schema=1, inspection=data["inspection"],
                                         rules={}, functions=functions)))
        self.tool("review", self.report, self.approved, "--decisions", self.author, error=error)

    def generate(self, error=None):
        self.tool("generate-package", self.entry, self.out, "--review", self.approved, error=error)
        require(not list(self.out.glob(".stage-*")), "leftover staging directory")
        if not error:
            pointer = json.loads((self.out / "current.json").read_bytes())
            image = self.out / pointer["image"]
            return image / self.module, json.loads((image / "bindings.json").read_bytes())

    def consumer(self, package):
        # Only the published package and installed compiler enter the consumer workspace.
        clean = self.root / "clean"
        clean.mkdir()
        shutil.copytree(package, clean / self.module)
        run(self.compiler, "create", "cli", "consumer", cwd=clean)
        app = clean / "consumer"
        with (app / "meo.toml").open("a") as manifest:
            manifest.write(f'\n[dependencies]\n{self.module}={{path="../{self.module}"}}\n')
        put(app / "src/consumer/main.meo", f'module consumer;\nimport std.console {{ print }};\n'
            f'import {self.module} as api;\nvoid main() {{ print(api.verify()); }}\n')
        run(self.compiler, "check", cwd=app)
        run(self.compiler, "build", cwd=app)
        output = run(self.compiler, "run", cwd=app).splitlines()
        return app, output


def adapters(compiler, root):
    p = Project(compiler, root, "example", "vendor.h", "provider.c", PUBLIC)
    put(p.pkg / "vendor.h", HEADER)
    put(p.pkg / "provider.c", PROVIDER)
    put(p.pkg / "VERSION", "1.0\n")
    functions = dict(next_value=dict(binding(VALUE), name="nextValue"), evaluations=binding(VALUE),
                     double_it=dict(binding(VALUE, VALUE), name="twice"),
                     COMBINE=dict(binding(VALUE, VALUE, VALUE), name="combine",
                                  macro=dict(result="int", parameters=["int", "int"])),
                     fill=binding(VALUE, VALUE, dict(kind="output", nullable=False, commit="zero"),
                                  errors="nonzero"),
                     sample=binding(dict(kind="tagged", tag="kind", equals=1, payload="data",
                                         member="code"), VALUE),
                     custom=dict(manual="separate package owns the custom context adapter"),
                     variable=dict(exclude="arbitrary variadic call"), deep=dict(exclude="unresolved graph"),
                     unbound=dict(exclude="missing implementation"))
    report = p.inspect(functions)
    p.review(functions)
    before = tree(p.pkg)
    image, rows = p.generate()
    require(set(rows) == set(functions) and {row["outcome"] for row in rows.values()} ==
            {"generated adapter", "manual adapter", "direct binding", "rejection"}, rows)
    require(rows["double_it"]["source"].startswith("example/vendor.h:5:") and
            rows["COMBINE"]["decision"] == "functions.COMBINE", rows)
    unit = (image / "bindings.c").read_text()
    require(unit.count("return COMBINE(") == 1 and "__alignof__" in unit and "__builtin_offsetof" in unit
            and "sizeof(union Data)" in unit and "sizeof(struct Event)" in unit, unit)
    app, output = p.consumer(image)
    require(output == ["42"], output)
    consumer = app.parent / "example/src/example/api.meo"
    put(consumer, PUBLIC.replace("twice(21)", "twice(2147483648)"))
    run(compiler, "run", cwd=app, error="c_int argument out of range")
    put(consumer, PUBLIC)
    require(run(compiler, "run", cwd=app) == "42", "consumer did not recover")
    old, built = tree(p.out), published(app)
    broken = deepcopy(functions)
    broken["COMBINE"]["macro"]["parameters"].pop()
    p.review(broken, error="fixed-arity")
    broken = dict(functions, deep=binding(dict(kind="void"), HANDLE))
    p.review(broken, error="pointer depth")
    p.review(dict(functions, variable=binding(VALUE, VALUE)), error="fixed C prototype")
    invalid = deepcopy(functions)
    invalid["sample"] = binding(dict(functions["sample"]["result"], member="fraction"), VALUE)
    p.review(invalid)
    p.generate(error="tag and member must be C int")
    p.review(dict(functions, unbound=binding(VALUE)))
    p.generate(error="unbound")
    p.review(functions)
    put(p.pkg / "provider.c", PROVIDER + "\n")
    p.generate(error="provider.c")
    put(p.pkg / "provider.c", PROVIDER)
    put(p.pkg / "bindings.h", "author file\n")
    p.generate(error="shadow an author file")
    require((p.pkg / "bindings.h").read_text() == "author file\n", "lost author header")
    (p.pkg / "bindings.h").unlink()
    put(p.pkg / "vendor.h", HEADER.replace("int kind;", "int pad; int kind;"))
    p.generate(error="changed")
    put(p.pkg / "vendor.h", HEADER)
    require(tree(p.pkg) == before and tree(p.out) == old and published(app) == built, "rollback failed")
    second, new_rows = p.generate()
    require(second != image and rows == new_rows and tree(second) == tree(image), "unstable regeneration")
    print("PASS", report["target"], "private bindings, macro evaluation, output rollback, tag and publication")


SQLITE = """module database;
import std.console { print };
public int64 verify() {
    unsafe {
        print(sqlite3_libversion_number());
        own NativeResource db = new NativeResource(null, sqlite3_close_v2);
        if (sqlite3_open(":memory:", db) != 0 || !db.isOpen()) { return -1; }
        print(db.isOpen());
        own NativeResource stmt = new NativeResource(null, sqlite3_finalize);
        if (prepare(db, "SELECT 6*7", stmt) != 0 || !stmt.isOpen()) { return -2; }
        print(stmt.isOpen());
        if (sqlite3_step(stmt) != 100) { return -3; }
        int64 answerValue = sqlite3_column_int(stmt, 0);
        if (sqlite3_step(stmt) != 101) { return -4; }
        print(stmt.close() ?? -1);
        print(stmt.close() == null);
        if (prepare(db, "SELECT FROM", stmt) == 0 || stmt.isOpen()) { return -6; }
        print(stmt.isOpen());
        print(db.close() ?? -1);
        print(db.close() == null);
        print(sqlite3_memory_highwater(0));
        print(sqlite3_shutdown());
        print(sqlite3_memory_used());
        return answerValue;
    }
}
"""


def sqlite_decisions():
    owned = dict(kind="owned", nullable=True, transfer="always")
    release = dict(kind="release", nullable=False)
    functions = dict(
        sqlite3_libversion_number=binding(VALUE),
        sqlite3_open=binding(VALUE, TEXT, dict(owned, release="sqlite3_close_v2"), errors="nonzero"),
        sqlite3_prepare_v2=dict(binding(VALUE, HANDLE, TEXT, dict(kind="constant", value=-1),
                                        dict(owned, release="sqlite3_finalize", parent=0),
                                        dict(kind="omit-output", nullable=True), errors="nonzero"),
                                name="prepare"),
        sqlite3_step=binding(VALUE, HANDLE, errors=dict(success=[100, 101])),
        sqlite3_column_int=binding(VALUE, HANDLE, VALUE),
        sqlite3_finalize=binding(VALUE, release, errors="nonzero"),
        sqlite3_close_v2=binding(VALUE, release, errors="nonzero"),
        sqlite3_memory_highwater=binding(VALUE, VALUE),
        sqlite3_shutdown=binding(VALUE, errors="nonzero"),
        sqlite3_memory_used=binding(VALUE))
    for fn in functions.values():
        fn["call"] = dict(fn["call"], blocking="may-block")
    return functions


def sqlite_project(compiler, root, archive, code):
    require(hashlib.sha3_256(archive.read_bytes()).hexdigest() == SQLITE_SHA3,
            "expected the pinned SQLite 3.55.0 amalgamation archive")
    p = Project(compiler, root, "database", "sqlite3.h", "sqlite3.c", code)
    with zipfile.ZipFile(archive) as source:
        for name in ("sqlite3.h", "sqlite3.c"):
            (p.pkg / name).write_bytes(source.read("sqlite-amalgamation-3550000/" + name))
    put(p.pkg / "VERSION", "3.55.0\n")
    functions = sqlite_decisions()
    if os.name != "nt":
        # SQLite defines libc feature macros before its first system header.
        # Compile it unchanged, before the driver adds its C validation prelude.
        clang = compiler.parent / "llvm/bin/clang"
        run(clang, "-std=c99", "-c", "sqlite3.c", "-o", "provider.o", cwd=p.pkg)
        run("/usr/bin/ar", "rcs", "provider.a", "provider.o", cwd=p.pkg)
        direct = sorted(set(functions) - {"sqlite3_prepare_v2"})
        path = p.pkg / "meo.toml"
        put(path, path.read_text().replace(',"sqlite3.c"', '') +
            'libraries=["provider.a"]\nlinked_symbols=' + json.dumps(direct) + "\n")
    return p, functions


def sqlite(compiler, root, archive):
    p, functions = sqlite_project(compiler, root, archive, SQLITE)
    report = p.inspect(functions)
    p.review(functions)
    package, rows = p.generate()
    require(set(rows) == set(functions) and rows["sqlite3_prepare_v2"]["outcome"] == "generated adapter"
            and sum(x["outcome"] == "direct binding" for x in rows.values()) == 9, rows)
    require("extern " not in SQLITE and {file.name for file in package.rglob("*.c")} ==
            ({"bindings.c", "sqlite3.c"} if os.name == "nt" else {"bindings.c"}),
            "unexpected handwritten native code")
    _, output = p.consumer(package)
    require(len(output) == 12 and output[0] == "3055000" and int(output[8]) > 0 and
            output[1:8] == ["true", "true", "0", "true", "false", "0", "true"], output)
    host = {"win32": "windows", "linux": "linux", "darwin": "macos"}[sys.platform]
    baseline = json.loads((ROOT / f"tests/baselines/native/{host}-sqlite.json").read_bytes())["scalar"]
    # Count live owners and successful status-bearing close calls. A second
    # close must return null, so it cannot count as another provider call.
    metrics = dict(result=int(output[11]), shutdown_status=int(output[9]), sqlite_live_bytes=int(output[10]),
                   opens=int(output[1] == "true"), closes=int(output[6] == "0"),
                   prepared=int(output[2] == "true"), finalized=int(output[3] == "0"),
                   failed_prepare_outputs=int(output[5] == "true"))
    require(all(value == baseline[key] for key, value in metrics.items()), (metrics, baseline))
    print("PASS", report["target"], "generated SQLite 3.55.0, 42, one statement and database retired,",
          output[8], "peak bytes, zero live bytes")
    return dict(target=report["target"], tools=report["tools"], clang=report["clang"], baseline=baseline["version"],
                amalgamation_sha3_256=SQLITE_SHA3, scalar=metrics, sqlite_peak_bytes=int(output[8]),
                files=tree(package), outcomes={name: row["outcome"] for name, row in rows.items()})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sqlite", type=Path)
    parser.add_argument("--if-available", action="store_true")
    parser.add_argument("--report", type=Path)
    args = parser.parse_args()
    os.environ.pop("MEO_CLANG", None)
    with tempfile.TemporaryDirectory(prefix="native generation ") as folder:
        compiler = args.compiler.resolve(strict=True)
        work = Path(folder).resolve()
        adapters(compiler, work / "adapters")
        if args.sqlite and args.if_available and not args.sqlite.exists():
            print("SKIP optional pinned SQLite amalgamation")
        elif args.sqlite:
            results = sqlite(compiler, work / "sqlite", args.sqlite)
            if args.report:
                put(args.report, json.dumps(results, sort_keys=True, indent=2) + "\n")
