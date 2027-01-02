"""Created project exercises checked package operations and explicit unsafe escapes."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import subprocess
import tempfile

from tests.interop.projects.native_project_tests import published, put, check_resource_projects

TYPES = """
#ifndef DEMO_TYPES
#define DEMO_TYPES
struct Db;
struct Stmt;
struct DemoOwner;
#endif
"""

BRIDGE = """
#include <stdio.h>
#include <stdlib.h>
struct Db { int children; };
struct Stmt { struct Db *db; int id; };
static struct Db demo_db;
static struct Stmt demo_stmt[2];
static int live, order_log, entries;
static struct Db *raw_db(void) { return &demo_db; }
/* Never dereference a deliberately mistyped pointer. */
static int raw_stmt(struct Stmt *s) { return (void *)s == (void *)&demo_db; }
static int checked_slot(struct Stmt **slot) {
    if (!slot) return -1;
    if (!*slot) return -2;
    if ((*slot != &demo_stmt[0] && *slot != &demo_stmt[1]) || !(*slot)->db) return -3;
    ++entries;
    return 1;
}
static int open_db(struct Db **out) {
    *out = &demo_db;
    ++live;
    return -7; /* Even failed opens can return a release obligation. */
}
static void dispose_db(struct Db *db) {
    if (db != &demo_db || db->children || live != 1) abort();
    --live;
    order_log = order_log * 10 + 1;
}
static void prepare_stmt(struct Db *db, struct Stmt **out, int i) {
    if (db != &demo_db || i < 0 || i > 1 || demo_stmt[i].db) abort();
    *out = &demo_stmt[i];
    **out = (struct Stmt){db, i + 2};
    ++db->children;
    ++live;
}
static void dispose_stmt(struct Stmt *s) {
    if (!s->db || !s->db->children) abort();
    --s->db->children;
    s->db = NULL;
    --live;
    order_log = order_log * 10 + s->id;
}
/* Stmt.db borrows the parent. Only scalar data leaves the adapter. */
static void prepare_readonly(struct Db *db, const struct Stmt **out) {
    struct Stmt *child = NULL;
    prepare_stmt(db, &child, 0);
    *out = child;
}
static int parent_count(const struct Stmt *s) {
    if (s != &demo_stmt[0] || s->db != &demo_db || live != 2) abort();
    return s->db->children;
}
static void dispose_readonly(const struct Stmt *s) {
    if (s != &demo_stmt[0]) abort();
    dispose_stmt(&demo_stmt[0]);
}
static int ledger(void) {
    int result = live ? -1 : order_log;
    order_log = 0;
    return result;
}
static int calls(void) { return entries; }
static int entered(int byte) { fputs("entered vendor", stderr); return byte; }
static int codec(unsigned char *out, int *written, const unsigned char *in,
                 const unsigned char *same, int n, int mode) {
    if (in != same || n != 2 || *written <= 0) return -8;
    if (in[0] != 65 || in[1] != 66) abort();
    ++entries;
    int cap = *written;
    out[0] = in[1];
    if (cap < 2) return -5;
    out[1] = in[0];
    *written = mode == 1 ? -1 : mode == 2 ? cap + 1 : 2;
    return 0;
}
"""

API = """module lifetest;
import std.console { print };
extern "C" c_int sqlite_lifetime();
extern "C" struct DemoOwner;
extern "C" c_owned DemoOwner demo_start(c_int fault);
extern "C" c_int demo_work(c_inout DemoOwner ownerValue);
extern "C" void demo_final(c_inout DemoOwner ownerValue);
extern "C" c_int demo_result(c_int fault);
extern "C" struct Db;
extern "C" struct Stmt;
extern "C" c_ptr Db raw_db();
extern "C" c_int raw_stmt(c_ptr Stmt s);
extern "C" c_int checked_slot(c_inout c_ptr Stmt? s);
extern "C" c_int open_db(c_owned_out Db dbValue);
extern "C" void dispose_db(c_inout Db dbValue);
extern "C" void prepare_stmt(c_inout Db dbValue, c_owned_out Stmt s, c_int iValue);
extern "C" void dispose_stmt(c_inout Stmt s);
extern "C" void prepare_readonly(c_inout Db dbValue, const c_owned_out Stmt s);
extern "C" c_int parent_count(c_in Stmt s);
extern "C" void dispose_readonly(c_in Stmt s);
extern "C" c_int ledger();
extern "C" c_int calls();
extern "C" c_int entered(c_int byteValue);
extern "C" c_int codec(c_inout uint8[] outValue, c_inout c_int written,
    c_in uint8[] inValue, c_in uint8[] sameValue, c_int nValue, c_int modeValue);
"""

PROGRAM = """
exception Stop {}
class Session {
    embed NativeResource<dispose_db> dbChild;
    embed NativeResource<dispose_stmt> firstChild dependsOn dbChild;
    embed NativeResource<dispose_stmt> secondChild dependsOn dbChild;
    constructor(bool partial) { unsafe {
        print(open_db(this.dbChild));
        prepare_stmt(this.dbChild, this.firstChild, 0);
        if (partial) { throw Stop(); }
        prepare_stmt(this.dbChild, this.secondChild, 1);
    } }
}
void exercise(bool partial) {
    own Session session = new Session(partial);
    throw Stop();
}
class ReadSession {
    embed NativeResource<dispose_db> dbChild;
    embed NativeResource<dispose_readonly> stmtChild dependsOn dbChild;
    constructor() { unsafe {
        open_db(this.dbChild);
        prepare_readonly(this.dbChild, this.stmtChild);
        print(parent_count(this.stmtChild));
    } }
}
void read_session() {
    own ReadSession session = new ReadSession();
}
int64 convert(weak NativeBuffer inputView, weak NativeBuffer destView, int64 atValue,
              int64 nValue, int64 capValue, int64 modeValue) {
    if (atValue < 0 || atValue > inputView.count() || nValue <= 0 ||
        nValue > inputView.count() - atValue || nValue > 2147483647 ||
        capValue <= 0 || capValue > destView.count() || capValue > 2147483647) { return -1; }
    own NativeBuffer copyOwner = new NativeBuffer(nValue);
    weak NativeBuffer copyView = copyOwner;
    own NativeBuffer stageOwner = new NativeBuffer(capValue);
    weak NativeBuffer stageView = stageOwner;
    int64 iValue = 0;
    while (iValue < nValue) { copyOwner[iValue] = inputView[atValue + iValue]; iValue = iValue + 1; }
    int64 written = capValue;
    unsafe {
        int64 rc = codec(stageView, written, copyView, copyView, nValue, modeValue);
        if (rc != 0) { return rc; }
    }
    if (written < 0 || written > capValue) { return -2; }
    iValue = 0;
    while (iValue < written) { destView[iValue] = stageOwner[iValue]; iValue = iValue + 1; }
    return written;
}
int64 offset() { print(71); return 1; }
void registry(int64 fault) { unsafe {
    own NativeResource ownerData = new NativeResource(demo_start(fault), demo_final);
    if (ownerData.isOpen()) {
        if (demo_work(ownerData) != 0) { throw Stop(); }
        ownerData.close();
    }
} }
void main() { unsafe {
    print(sqlite_lifetime());
    int64 fault = 0;
    while (fault <= 8) {
        try { registry(fault); } catch (Stop errorValue) {}
        print(demo_result(fault));
        fault = fault + 1;
    }
    NativePtr raw = raw_db();
    print(raw_stmt(raw));
    NativePtr emptyValue;
    print(checked_slot(null)); print(checked_slot(emptyValue)); print(checked_slot(raw));
    print(calls());
    try { exercise(true); } catch (Stop e) { print(ledger()); }
    try { exercise(false); } catch (Stop secondValue) { print(ledger()); }
    read_session();
    print(ledger());
    own NativeBuffer srcOwner = new NativeBuffer(1);
    weak NativeBuffer srcView = srcOwner;
    own NativeBuffer dst = new NativeBuffer(2);
    weak NativeBuffer dstView = dst;
    dst[0] = 99;
    print(convert(srcView, dstView, 0, 1, 0, 0));
    print(convert(srcView, dstView, 1, 9223372036854775807, 2, 0));
    print(convert(srcView, dstView, -1, 1, 2, 0));
    print(convert(srcView, dstView, 0, 1, 3, 0));
    print(calls());
    int64 offsetValue = offset();
    print(72);
    srcOwner.resize(3);
    srcOwner[1] = 65;
    srcOwner[2] = 66;
    print(convert(srcView, dstView, offsetValue, 2, 1, 0));
    print(convert(srcView, dstView, 1, 2, 2, 1));
    print(convert(srcView, dstView, 1, 2, 2, 2));
    print(dst[0]);
    print(convert(srcView, dstView, 1, 2, 2, 0));
    print(dst.readUtf8(0, 2)); print(calls());
} }
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--flow", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    env = dict(os.environ)
    with tempfile.TemporaryDirectory(prefix="meo lifetime ") as folder:
        root = Path(folder).resolve()
        app = root / "lifetest"

        def run(*cmd, reject="", cwd=app):
            r = subprocess.run([compiler, *cmd], cwd=cwd, env=env, capture_output=True,
                               text=True, timeout=120)
            if (r.returncode != int(bool(reject)) or reject not in r.stderr or
                    "entered vendor" in r.stderr):
                raise RuntimeError(r)
            return r.stdout.splitlines()

        run("create", "cli", "lifetest", cwd=root)
        with (app / "meo.toml").open("a") as manifest:
            manifest.write('\n[native]\nsource="bridge.h"\nunits=["sqlite.c"]\nheaders=["types.h"]\n')
        put(app / "types.h", TYPES)
        adapter = TESTS / "interop/providers/native/native_lifetime_adapter.h"
        put(app / "sqlite.c", adapter.with_name("native_sqlite_lifetime.c").read_text())
        put(app / "bridge.h", "int sqlite_lifetime(void);\n" + BRIDGE + adapter.read_text())
        source = app / "src/lifetest/main.meo"
        put(source, API + PROGRAM)
        run("check")
        expected = ["0"] + ["1"] * 9 + "1 -1 -2 -3 0 -7 21 -7 321 1 21 -1 -1 -1 -1 0 71 72 -5 -2 -2 99 2 BA 4".split()
        for flags in [(), ("--debug",)]:
            run("build", *flags)
            if flags:
                result = subprocess.run([app / "build/debug" / ("lifetest" + compiler.suffix)],
                                        cwd=app, capture_output=True, text=True, timeout=30, check=True)
                actual = result.stdout.splitlines()
            else:
                actual = run("run")
            if actual != expected:
                raise RuntimeError((expected, actual))
        saved = published(app)
        put(source, """module lifetest;
export "C" void grow(own NativeBuffer dataOwner) { dataOwner.resize(3); }
void main() {
    own NativeBuffer dataOwner = new NativeBuffer(1);
    weak NativeBuffer dataView = dataOwner;
    grow(dataView);
}
""")
        for cmd in ("check", "build"):
            run(cmd, reject="cannot forward a scoped buffer to a C export")
            if published(app) != saved:
                raise RuntimeError("failed scoped forward replaced output")
        db = "own NativeResource db = new NativeResource(null, dispose_db); open_db(db); "
        mutable = "own NativeResource stmt = new NativeResource(null, dispose_stmt); "
        readonly = "own NativeResource stmt = new NativeResource(null, dispose_readonly); "
        for body, diagnostic in [
            (mutable + "open_db(stmt);", "identical native pointee"),
            (db + mutable + "prepare_readonly(db, stmt);", "identical native pointee"),
            (db + readonly + "prepare_stmt(db, stmt, 0);", "identical native pointee"),
            (db + readonly + "prepare_readonly(db, stmt); dispose_stmt(stmt);",
             "const NativeResource cannot be passed to mutable C pointer"),
            ("NativeConstPtr slotValue; checked_slot(slotValue);",
             "C pointer-to-pointer argument requires a matching"),
            ("NativePtr ptr = raw_db(); own Check fnOwner = () { return ptr == null; };",
             "closure cannot capture native pointer"),
        ]:
            put(source, API + "alias Check = bool Function();\nvoid main() { unsafe { " + body + " } }")
            run("build", reject=diagnostic)
            if published(app) != saved:
                raise RuntimeError("failed handle check replaced output: " + body)
        put(source, API + 'extern "C" struct Bad { c_ptr Db parentValue as "parent"; } void main() {}')
        run("build", reject="C struct fields must be")
        if published(app) != saved:
            raise RuntimeError("unsupported pointer member replaced output")
        put(source, API + """void main() { unsafe {
            own NativeBuffer bufOwner = new NativeBuffer(2);
            own NativeView viewOwner = new NativeView(bufOwner, 0, 2);
            bufOwner.resize(4);
            print(entered(viewOwner[0]));
        } }""")
        run("run", reject="MEO native view invalid")
        print("PASS SQLite, registry, private pointer members, typed slots, view expiry, dependencies and staged byte counts")
        if args.flow:
            check_resource_projects(compiler, root, env)


if __name__ == "__main__":
    main()
