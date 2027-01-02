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
    own Box boxOwner = new Box(99);
    weak Box boxView = &boxOwner;
    own Task<void> job = async { boxView?.read(); };
    waitStarted(1);
    unsafe {
        field_resume();
        print(boxOwner.itemChild.copyUtf8Z(1));
    }
}
"""
BUSY_ERROR = "MEO native resource has pending operations"
BUSY_VIEW = FIELDS + """
void main() {
    own Box boxOwner = new Box(0);
    weak Box boxView = &boxOwner;
    unsafe {
        own NativeResource local = new NativeResource(field_open(99), field_drop);
        own NativeView viewOwner = new NativeView(local, 0, 1);
        boxOwner.itemChild = transfer local;
        own Task<void> job = async { boxView?.read(); };
        waitStarted(1);
        field_resume();
        print(viewOwner[0]);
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
extern "C" c_owned uint8 field_open(int64 nValue);
extern "C" void field_drop(c_inout uint8 itemValue);
extern "C" void other_drop(c_inout uint8 itemValue);
extern "C" c_owned uint8 extra(c_owned_out uint8 itemValue);
extern "C" int64 field_work(c_inout uint8 dataValue, int64 nValue, c_in uint8 itemValue, NativePtr ctxValue);
extern "C" int64 mismatch(c_inout uint8 dataValue, int64 nValue, c_in uint16 itemValue);
extern "C" int64 pair(c_inout uint8 dataValue, int64 nValue, c_in uint8 aValue, c_in uint8 bValue);
class Box {
    embed NativeResource<field_drop> itemChild;
    embed NativeResource<field_drop> childData dependsOn itemChild;
}
void main() {
    own Box boxOwner = new Box();
    own NativeBuffer bufOwner = new NativeBuffer(1);
"""
    new = "boxOwner.itemChild = new NativeResource(field_open(1), field_drop);"
    work = "bufOwner.runAsync(field_work, boxOwner.itemChild, -1);"
    for statement, message in (
        (new, "NativeResource field construction requires an unsafe block"),
        (work, "runAsync requires an unsafe block"),
        ("unsafe { " + new.replace("field_drop", "other_drop") + " }", "release contracts do not match"),
        ("unsafe { " + new.replace("field_open(1)", "null") + " }", "requires a direct external factory call"),
        ("unsafe { " + new.replace("itemChild", "childData") + " }", "cannot directly construct a dependent"),
        ("unsafe { own NativeResource outOwner = new NativeResource(null, field_drop); " +
         new.replace("field_open(1)", "extra(outOwner)") + " }", "cannot consume resources or use owned outputs"),
        ("unsafe { " + new + " if (boxOwner.itemChild.isOpen()) { " + new + " } }", "is already open"),
        ("unsafe { " + new + " boxOwner.itemChild.close(); " + work + " }", "is closed"),
        ("unsafe { " + work.replace("itemChild", "childData") + " }", "requires an independent NativeResource field"),
        ("unsafe { " + work.replace("field_work", "mismatch") + " }", "resource does not match"),
        ("unsafe { bufOwner.runAsync(pair, boxOwner.itemChild, boxOwner.itemChild, -1); }", "requires distinct resource owners"),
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
        build(FIELDS + "\nvoid main() { own Box boxOwner = new Box(1); boxOwner.read(); boxOwner.open(2); }\n")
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
