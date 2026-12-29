"""Check the lexical transfer boundary and publication through a real CLI project."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


HEADER = """#include <stdint.h>
#include <stdlib.h>
static int drops;
static uint8_t *open_item(void) {
    uint8_t *item = malloc(1);
    if (!item) abort();
    return item;
}
static void drop_item(uint8_t *item) { ++drops; free(item); }
static int drop_count(void) { return drops; }
static _Bool consume_item(uint8_t *item) { drop_item(item); return 1; }
"""

PREFIX = """module owners;
import std.console { print };
extern "C" c_owned uint8 open_item();
extern "C" void drop_item(c_inout uint8 v_p);
extern "C" c_int drop_count();
extern "C" bool consume_item(c_take_if_true uint8 v_p);
NativeResource<drop_item> makeItem() {
    unsafe {
        NativeResource s_item = new NativeResource(open_item(), drop_item);
        return transfer s_item;
    }
}
class Box {
    NativeResource<drop_item> e_item;
    constructor() { unsafe { this.e_item = transfer makeItem(); } }
    NativeResource<drop_item> take() { unsafe { return transfer this?.e_item; } }
}
"""

GOOD = PREFIX + """void useItems() {
    Box s_box = new Box();
    NativeResource s_src = new NativeResource(null, drop_item);
    unsafe { s_src = transfer s_box.take(); }
    unsafe {
        NativeResource s_dst = new NativeResource(transfer s_src);
        print(s_src.isOpen());
        print(s_dst.isOpen());
        s_dst = transfer makeItem();
        print(consume_item(transfer s_dst));
    }
}
void main() {
    useItems();
    unsafe { print(drop_count()); }
}
"""

EDGE = "transfer requires an unsafe block"
MOVE = "NativeResource s_dst = new NativeResource(transfer makeItem());"
BODY = """void main() {
    Box s_box = new Box();
    NativeResource s_src = new NativeResource(null, drop_item);
    unsafe { s_src = transfer makeItem(); }
"""


def invalid_programs():
    start = PREFIX + "alias Action = void Function();\n" + BODY
    for statement in (
        "transfer s_src;",
        "NativeResource s_dst = new NativeResource(transfer s_src);",
        "s_src = transfer s_box.e_item;",
        "s_box.e_item = transfer s_src;",
        "s_src = transfer s_box.take();",
        "consume_item(transfer s_src);",
        "if (true) { " + MOVE + " }",
        "unsafe { Task<void> s_job = async { " + MOVE + " }; }",
        "unsafe { Isolate<void> s_job = isolate { " + MOVE + " }; }",
        "unsafe { Action s_call = () { " + MOVE + " }; }",
    ):
        yield start + statement + "\n}\n", start.count("\n") + 1, EDGE
    method = PREFIX.replace("unsafe { return transfer this?.e_item; }",
                            "return transfer this?.e_item;")
    yield method + "void main() {}\n", method.split("return transfer this?")[0].count("\n") + 1, EDGE
    yield (PREFIX + "NativeResource<drop_item> relay() { return transfer makeItem(); }\nvoid main() {}\n",
           PREFIX.count("\n") + 1, EDGE)
    yield (PREFIX + "void relay<T : value>(T v_n) { " + MOVE + " }\n"
           "void main() { unsafe { relay<int64>(1); } }\n", PREFIX.count("\n") + 1, EDGE)
    yield (start + "unsafe { transfer s_src; }\n}\n", start.count("\n") + 1,
           "only supported for a native transfer parameter")
    # Unsafe authorizes the expression only. An ordinary object cannot move.
    yield (start + "unsafe { NativeResource s_dst = new NativeResource(transfer s_box); }\n}\n",
           start.count("\n") + 1, "requires transfer of a strong NativeResource")


def invoke(directory, *args, status=0):
    p = subprocess.run(args, cwd=directory, capture_output=True, text=True, timeout=60)
    if (p.returncode != status or re.search(
            r"ALARM|accounting mismatch|live allocation at exit|Sanitizer|runtime error:", p.stderr)):
        raise RuntimeError(p)
    return p


def check(root, compiler):
    invoke(root, compiler, "create", "cli", "owners")
    app = root / "owners"
    source = app / "src/owners/main.meo"
    header = app / "provider.h"
    header.write_text(HEADER, encoding="utf-8")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.h"\n')
    source.write_text(GOOD, encoding="utf-8")
    invoke(app, compiler, "check")
    invoke(app, compiler, "build")
    exe = app / "build" / ("owners" + compiler.suffix)
    expected = ["false", "true", "true", "2"]
    if invoke(app, compiler, "run").stdout.splitlines() != expected:
        raise RuntimeError("unexpected ownership or release counts")
    saved = exe.read_bytes()
    for i, (program, line, diagnostic) in enumerate(invalid_programs(), 1):
        source.write_text(program, encoding="utf-8")
        for command in (("check",), ("build",), ("--emit-c", "--c-header", header, source, "bad.c")):
            p = invoke(app, compiler, *command, status=1)
            if diagnostic not in p.stderr or f"main.meo:{line}:" not in p.stderr:
                raise RuntimeError((i, line, p))
        if exe.read_bytes() != saved:
            raise RuntimeError(f"case {i} replaced the previous executable")
    if invoke(app, exe).stdout.splitlines() != expected:
        raise RuntimeError("last successful build no longer runs")
    source.write_text(GOOD, encoding="utf-8")
    if invoke(app, compiler, "run").stdout.splitlines() != expected:
        raise RuntimeError("repair failed")
    print(f"PASS {i} transfer rejections via check, build and emit, rollback, release counts and repair")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    with tempfile.TemporaryDirectory(prefix="meo-transfer-") as tmp:
        check(Path(tmp).resolve(), parser.parse_args().compiler.resolve(strict=True))
