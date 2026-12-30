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
extern "C" c_owned DemoOwner demo_start(c_int v_fault);
extern "C" c_int demo_work(c_inout DemoOwner v_owner);
extern "C" void demo_final(c_inout DemoOwner v_owner);
extern "C" c_int demo_result(c_int v_fault);
extern "C" struct Db;
extern "C" struct Stmt;
extern "C" c_ptr Db raw_db();
extern "C" c_int raw_stmt(c_ptr Stmt v_s);
extern "C" c_int checked_slot(c_inout c_ptr Stmt? v_s);
extern "C" c_int open_db(c_owned_out Db v_db);
extern "C" void dispose_db(c_inout Db v_db);
extern "C" void prepare_stmt(c_inout Db v_db, c_owned_out Stmt v_s, c_int v_i);
extern "C" void dispose_stmt(c_inout Stmt v_s);
extern "C" void prepare_readonly(c_inout Db v_db, const c_owned_out Stmt v_s);
extern "C" c_int parent_count(c_in Stmt v_s);
extern "C" void dispose_readonly(c_in Stmt v_s);
extern "C" c_int ledger();
extern "C" c_int calls();
extern "C" c_int entered(c_int v_byte);
extern "C" c_int codec(c_inout uint8[] v_out, c_inout c_int v_written,
    c_in uint8[] v_in, c_in uint8[] v_same, c_int v_n, c_int v_mode);
"""

PROGRAM = """
exception Stop {}
class Session {
    NativeResource<dispose_db> e_db;
    NativeResource<dispose_stmt> e_first dependsOn e_db;
    NativeResource<dispose_stmt> e_second dependsOn e_db;
    constructor(bool v_partial) { unsafe {
        print(open_db(this.e_db));
        prepare_stmt(this.e_db, this.e_first, 0);
        if (v_partial) { throw Stop(); }
        prepare_stmt(this.e_db, this.e_second, 1);
    } }
}
void exercise(bool v_partial) {
    Session s_session = new Session(v_partial);
    throw Stop();
}
class ReadSession {
    NativeResource<dispose_db> e_db;
    NativeResource<dispose_readonly> e_stmt dependsOn e_db;
    constructor() { unsafe {
        open_db(this.e_db);
        prepare_readonly(this.e_db, this.e_stmt);
        print(parent_count(this.e_stmt));
    } }
}
void read_session() {
    ReadSession s_session = new ReadSession();
}
int64 convert(NativeBuffer w_input, NativeBuffer w_dest, int64 v_at,
              int64 v_n, int64 v_cap, int64 v_mode) {
    if (v_at < 0 || v_at > w_input.count() || v_n <= 0 ||
        v_n > w_input.count() - v_at || v_n > 2147483647 ||
        v_cap <= 0 || v_cap > w_dest.count() || v_cap > 2147483647) { return -1; }
    NativeBuffer s_copy = new NativeBuffer(v_n);
    NativeBuffer w_copy = s_copy;
    NativeBuffer s_stage = new NativeBuffer(v_cap);
    NativeBuffer w_stage = s_stage;
    int64 v_i = 0;
    while (v_i < v_n) { s_copy[v_i] = w_input[v_at + v_i]; v_i = v_i + 1; }
    int64 v_written = v_cap;
    unsafe {
        int64 v_rc = codec(w_stage, v_written, w_copy, w_copy, v_n, v_mode);
        if (v_rc != 0) { return v_rc; }
    }
    if (v_written < 0 || v_written > v_cap) { return -2; }
    v_i = 0;
    while (v_i < v_written) { w_dest[v_i] = s_stage[v_i]; v_i = v_i + 1; }
    return v_written;
}
int64 offset() { print(71); return 1; }
void registry(int64 v_fault) { unsafe {
    NativeResource s_owner = new NativeResource(demo_start(v_fault), demo_final);
    if (s_owner.isOpen()) {
        if (demo_work(s_owner) != 0) { throw Stop(); }
        s_owner.close();
    }
} }
void main() { unsafe {
    print(sqlite_lifetime());
    int64 v_fault = 0;
    while (v_fault <= 8) {
        try { registry(v_fault); } catch (Stop v_error) {}
        print(demo_result(v_fault));
        v_fault = v_fault + 1;
    }
    NativePtr v_raw = raw_db();
    print(raw_stmt(v_raw));
    NativePtr v_empty;
    print(checked_slot(null)); print(checked_slot(v_empty)); print(checked_slot(v_raw));
    print(calls());
    try { exercise(true); } catch (Stop v_e) { print(ledger()); }
    try { exercise(false); } catch (Stop v_second) { print(ledger()); }
    read_session();
    print(ledger());
    NativeBuffer s_src = new NativeBuffer(1);
    NativeBuffer w_src = s_src;
    NativeBuffer s_dst = new NativeBuffer(2);
    NativeBuffer w_dst = s_dst;
    s_dst[0] = 99;
    print(convert(w_src, w_dst, 0, 1, 0, 0));
    print(convert(w_src, w_dst, 1, 9223372036854775807, 2, 0));
    print(convert(w_src, w_dst, -1, 1, 2, 0));
    print(convert(w_src, w_dst, 0, 1, 3, 0));
    print(calls());
    int64 v_offset = offset();
    print(72);
    s_src.resize(3);
    s_src[1] = 65;
    s_src[2] = 66;
    print(convert(w_src, w_dst, v_offset, 2, 1, 0));
    print(convert(w_src, w_dst, 1, 2, 2, 1));
    print(convert(w_src, w_dst, 1, 2, 2, 2));
    print(s_dst[0]);
    print(convert(w_src, w_dst, 1, 2, 2, 0));
    print(s_dst.readUtf8(0, 2)); print(calls());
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
export "C" void grow(NativeBuffer s_data) { s_data.resize(3); }
void main() {
    NativeBuffer s_data = new NativeBuffer(1);
    NativeBuffer w_data = s_data;
    grow(w_data);
}
""")
        for cmd in ("check", "build"):
            run(cmd, reject="cannot forward a scoped buffer to a C export")
            if published(app) != saved:
                raise RuntimeError("failed scoped forward replaced output")
        db = "NativeResource s_db = new NativeResource(null, dispose_db); open_db(s_db); "
        mutable = "NativeResource s_stmt = new NativeResource(null, dispose_stmt); "
        readonly = "NativeResource s_stmt = new NativeResource(null, dispose_readonly); "
        for body, diagnostic in [
            (mutable + "open_db(s_stmt);", "identical native pointee"),
            (db + mutable + "prepare_readonly(s_db, s_stmt);", "identical native pointee"),
            (db + readonly + "prepare_stmt(s_db, s_stmt, 0);", "identical native pointee"),
            (db + readonly + "prepare_readonly(s_db, s_stmt); dispose_stmt(s_stmt);",
             "const NativeResource cannot be passed to mutable C pointer"),
            ("NativeConstPtr v_slot; checked_slot(v_slot);",
             "C pointer-to-pointer argument requires a matching"),
            ("NativePtr v_ptr = raw_db(); Check s_fn = () { return v_ptr == null; };",
             "closure cannot capture native pointer"),
        ]:
            put(source, API + "alias Check = bool Function();\nvoid main() { unsafe { " + body + " } }")
            run("build", reject=diagnostic)
            if published(app) != saved:
                raise RuntimeError("failed handle check replaced output: " + body)
        put(source, API + 'extern "C" struct Bad { c_ptr Db v_parent as "parent"; } void main() {}')
        run("build", reject="C struct fields must be")
        if published(app) != saved:
            raise RuntimeError("unsupported pointer member replaced output")
        put(source, API + """void main() { unsafe {
            NativeBuffer s_buf = new NativeBuffer(2);
            NativeView s_view = new NativeView(s_buf, 0, 2);
            s_buf.resize(4);
            print(entered(s_view[0]));
        } }""")
        run("run", reject="MEO native view invalid")
        print("PASS SQLite, registry, private pointer members, typed slots, view expiry, dependencies and staged byte counts")
        if args.flow:
            check_resource_projects(compiler, root, env)


if __name__ == "__main__":
    main()
