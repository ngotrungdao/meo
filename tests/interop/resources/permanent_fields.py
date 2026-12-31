"""Permanent native fields, deferred release and normal CLI publication."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import re
import shutil
import tempfile

from meow.tests.integration.graphics.sdl import ROOT, toolchain
from tests.support.project import invoke as run

FIX = ROOT / "tests"

HERE = FIX / "interop/resources/permanent_fields"
FIELDS = (HERE / "fields.meo").read_text(encoding="utf-8")
LIFETIME = FIELDS + "\n" + (HERE / "lifetime.meo").read_text(encoding="utf-8")
SIBLINGS = FIELDS + "\n" + (HERE / "siblings.meo").read_text(encoding="utf-8")
EXPECTED = "10\n10"
BUSY = FIELDS + """
void main() {
    Box s_box = new Box(99);
    Box w_box = s_box;
    Task<void> s_job = async { w_box?.read(); };
    waitStarted(1);
    unsafe {
        field_resume();
        print(s_box.e_item.copyUtf8Z(1));
    }
}
"""
BUSY_ERROR = "MEO native resource has pending operations"
BUSY_VIEW = FIELDS + """
void main() {
    Box s_box = new Box(0);
    Box w_box = s_box;
    unsafe {
        NativeResource s_local = new NativeResource(field_open(99), field_drop);
        NativeView s_view = new NativeView(s_local, 0, 1);
        s_box.e_item = transfer s_local;
        Task<void> s_job = async { w_box?.read(); };
        waitStarted(1);
        field_resume();
        print(s_view[0]);
    }
}
"""


def check_packages():
    # Ignore strings, line comments and block comments, including HTTP vocabulary.
    tokens = re.compile(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\btransfer\b', re.S)
    for file in (ROOT / "stdlib").rglob("*.meo"):
        text = file.read_text(encoding="utf-8")
        for match in tokens.finditer(text):
            if match[0] == "transfer":
                raise RuntimeError((file, text.count("\n", 0, match.start()) + 1, "stdlib transfer"))


def rejections():
    start = """module fields;
extern "C" c_owned uint8 field_open(int64 v_n);
extern "C" void field_drop(c_inout uint8 v_item);
extern "C" void other_drop(c_inout uint8 v_item);
extern "C" c_owned uint8 extra(c_owned_out uint8 v_item);
extern "C" int64 field_work(c_inout uint8 v_data, int64 v_n, c_in uint8 v_item, NativePtr v_ctx);
extern "C" int64 mismatch(c_inout uint8 v_data, int64 v_n, c_in uint16 v_item);
extern "C" int64 pair(c_inout uint8 v_data, int64 v_n, c_in uint8 v_a, c_in uint8 v_b);
class Box {
    NativeResource<field_drop> e_item;
    NativeResource<field_drop> e_child dependsOn e_item;
}
void main() {
    Box s_box = new Box();
    NativeBuffer s_buf = new NativeBuffer(1);
"""
    new = "s_box.e_item = new NativeResource(field_open(1), field_drop);"
    work = "s_buf.runAsync(field_work, s_box.e_item, -1);"
    for statement, message in (
        (new, "NativeResource field construction requires an unsafe block"),
        (work, "runAsync requires an unsafe block"),
        ("unsafe { " + new.replace("field_drop", "other_drop") + " }", "release contracts do not match"),
        ("unsafe { " + new.replace("field_open(1)", "null") + " }", "requires a direct external factory call"),
        ("unsafe { " + new.replace("e_item", "e_child") + " }", "cannot directly construct a dependent"),
        ("unsafe { NativeResource s_out = new NativeResource(null, field_drop); " +
         new.replace("field_open(1)", "extra(s_out)") + " }", "cannot consume resources or use owned outputs"),
        ("unsafe { " + new + " if (s_box.e_item.isOpen()) { " + new + " } }", "is already open"),
        ("unsafe { " + new + " s_box.e_item.close(); " + work + " }", "is closed"),
        ("unsafe { " + work.replace("e_item", "e_child") + " }", "requires an independent NativeResource field"),
        ("unsafe { " + work.replace("field_work", "mismatch") + " }", "resource does not match"),
        ("unsafe { s_buf.runAsync(pair, s_box.e_item, s_box.e_item, -1); }", "requires distinct resource owners"),
    ):
        yield start + statement + "\n}\n", start.count("\n") + 1, message


def project(root, c):
    check_packages()
    run(root, c, "create", "cli", "fields")
    app = root / "fields"
    src = app / "src/fields/main.meo"
    exe = app / "build" / ("fields" + c.suffix)
    shutil.copyfile(HERE / "provider.c", app / "provider.c")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.c"\n')
    valid = "module fields;\n" + LIFETIME
    src.write_text(valid, encoding="utf-8")
    run(app, c, "check")
    run(app, c, "build")

    def verify(*args):
        p = run(app, *args)
        if p.stdout.strip() != EXPECTED or "unobserved" in p.stderr:
            raise RuntimeError(p)

    verify(c, "run")
    run(app, c, "build", "--debug")
    verify(exe.parent / "debug" / exe.name)
    saved = exe.read_bytes()
    for i, (source, line, message) in enumerate(rejections(), 1):
        src.write_text(source, encoding="utf-8")
        for command in ("check", "build"):
            p = run(app, c, command, status=1)
            if message not in p.stderr or f"main.meo:{line}:" not in p.stderr or exe.read_bytes() != saved:
                raise RuntimeError((i, message, p))
    verify(exe)
    src.write_text("module fields;\n" + SIBLINGS, encoding="utf-8")
    run(app, c, "check")
    run(app, c, "build")
    run(app, c, "run")
    for program in (BUSY, BUSY_VIEW):
        src.write_text("module fields;\n" + program, encoding="utf-8")
        run(app, c, "build")
        busy = run(app, exe, status=1)
        if busy.stdout or BUSY_ERROR not in busy.stderr:
            raise RuntimeError(busy)
    src.write_text(valid, encoding="utf-8")
    verify(c, "run")
    print(f"PASS permanent fields, release/debug, 10 releases, cancellation, {i} rejections and rollback", flush=True)


def allocations(root, c, *, case=None):
    src = root / "fields.meo"
    exe = root / ("tracked" + c.suffix)

    def build(program):
        src.write_text(program, encoding="utf-8")
        run(root, c, "--emit-c", "--c-header", HERE / "provider.h", src, "program.c")
        run(root, *toolchain(c), "-I", root, "-I", FIX, "-I", HERE, "-I", c.parent / "stdlib",
            "-DMEO_RUNTIME_VALIDATE", "-DISOLATE_PROBE", "-DMEO_WORKERS=1", "-DMEO_COUNT_ATTEMPTS",
            "-DMEO_REPORT_LIVE_BYTES", "-DMEO_REPORT_DENIAL", HERE / "account.c", "-lm", "-o", exe)

    def tracked(*args, status=0, output="", owners=None):
        p = run(root, exe, *args, status=status)
        counts = re.search(r"^owners (\d+) releases \1 pending 0$", p.stderr, re.M)
        if (not re.search(r"^peak \d+ final 0$", p.stderr, re.M) or not counts or
                (owners is not None and int(counts[1]) != owners) or
                p.stdout.strip() != output or "unobserved" in p.stderr):
            raise RuntimeError(p)
        return p.stderr

    if case:
        program, owners = case
        build(program)
    else:
        owners = 3
        build(LIFETIME)
        tracked(output=EXPECTED, owners=10)
        build(SIBLINGS)
        tracked(owners=2)
        for busy in (BUSY, BUSY_VIEW):
            build(busy)
            if BUSY_ERROR not in tracked(status=1, owners=1):
                raise RuntimeError("synchronous read during a field lease")
        build(FIELDS + "\nvoid main() { Box s_box = new Box(1); s_box.read(); s_box.open(2); }\n")
        if "native resource field is already open" not in tracked(status=1, owners=1):
            raise RuntimeError("live field accepted a second acquisition")

        # The synchronous caller waits for both workers. Its allocation order
        # is reproducible without injecting faults into the task coordination.
        build(FIELDS + "\nvoid main() { exercise(); }\n")
    count = int(re.search(r"allocation attempts (\d+)", tracked("count", owners=owners))[1])
    if not 0 < count <= 512:
        raise RuntimeError(count)
    for site in range(1, count + 1):
        for mode in ("single", "repeat"):
            error = tracked(str(site), mode, status=1)
            if f"denied allocation {site}" not in error.splitlines() or not re.search(
                    r"allocation failed|weak handle acquisition failed|exception storage failed|OutOfMemoryException",
                    error):
                raise RuntimeError((site, mode, error))
    tracked(owners=owners)
    if case:
        print(f"PASS {owners} balanced releases, {count} single and persistent denials, zero live bytes and retry")
        return
    print(f"PASS field leases, live-field rejection, {count} single and persistent denials, zero live bytes and retry")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=("project", "allocations"))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-fields-") as folder:
        for test in (project, allocations):
            if args.only in (None, test.__name__):
                test(Path(folder).resolve(), args.compiler.resolve(strict=True))
