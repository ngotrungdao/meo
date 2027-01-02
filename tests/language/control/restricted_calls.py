"""Phase 30.2. Restricted calls must be rejected even without a scheduler."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

DECL = """import std.console { print };
alias Action = void Function();
void safe() {}
void pause() { yield(); }
enum Mode {
    Ready
    void waitHere() { yield(); }
    void run(Action fnValue) { fnValue(); }
}
int64 argument() { yield(); return 1; }
class Base { constructor() {} }
class Implicit extends Base { constructor(int64 nValue) {} }
class Explicit extends Base { constructor(int64 nValue) { super(); } }
class Plain extends Base {}
interface Work { void execute(); }
class Slow implements Work { void execute() { yield(); } }
class Worker { virtual void finish() {} }
class Delayed extends Worker { override void finish() { yield(); } }
class Box {
    Action jobValue;
    void install() { this?.jobValue = pause; }
}
void generic<T : value>(T xValue) { yield(); }
"""
VALID = DECL + """
void main() {
    own Channel<string> q = new Channel<string>(1, 128);
    Sender<string> tx = q.sender();
    Receiver<string> rx = q.receiver();
    Mode modeValue = Mode.Ready;
    own Worker workerOwner = new Worker();
    Action boundValue = workerOwner.finish;
    own Task<void> peerOwner = async { yield(); };
    atomic {
        own Plain plainOwner = new Plain();
        boundValue();
        modeValue.run(safe);
        tx.trySend("copied" + " message");
    }
    try {
        modeValue.waitHere();
        own Implicit ok = new Implicit(argument());
        own Explicit otherOwner = new Explicit(argument());
    } finally {
        ReceiveResult<string> msgValue = rx.tryReceive();
        if (msgValue.status == ChannelStatus.Received) { print(msgValue.value); }
        modeValue.run(safe);
        boundValue();
    }
    await peerOwner;
}
"""
CASES = [
    ("", "yield();"),
    ("Mode modeValue = Mode.Ready;", "modeValue.waitHere();"),
    ("Mode modeValue = Mode.Ready;", "modeValue.run(pause);"),
    ("", "own Implicit boxOwner = new Implicit(argument());"),
    ("", "own Explicit boxOwner = new Explicit(argument());"),
    ("weak Implicit emptyView;", "own Implicit boxOwner = new Implicit.copy(emptyView) ?? new Implicit(argument());"),
    ("own Slow slowOwner = new Slow(); weak Work viewData = &slowOwner;", "viewData?.execute();"),
    ("", "generic<int64>(7);"),
    ("own Worker workerOwner = new Delayed(); Action boundValue = workerOwner.finish;", "boundValue();"),
    ("own Box boxOwner = new Box(); boxOwner.jobValue = safe; boxOwner.install(); Action copyValue = boxOwner.jobValue;", "copyValue();"),
    ("own Box boxOwner = new Box(); boxOwner.jobValue = safe; Action setValue = boxOwner.install; setValue(); Action copyValue = boxOwner.jobValue;", "copyValue();"),
]


def invalid():
    for setup, call in CASES:
        for region in ("atomic", "finally"):
            start = "atomic" if region == "atomic" else "try {} finally"
            for peer in ("", "own Task<void> peerOwner = async { yield(); };"):
                yield DECL + f"void main() {{\n    {peer}\n    {setup}\n    {start} {{\n        {call}\n    }}\n}}\n", region
    yield DECL + """void use(weak NativeBuffer outputView) {
    Mode modeValue = Mode.Ready;
    modeValue.waitHere();
}
void main() {}
""", "borrow"


def project(root, c):
    invoke(root, c, "create", "cli", "region")
    app = root / "region"
    src = app / "src/region/main.meo"
    exe = app / "build" / ("region" + c.suffix)
    src.write_text("module region;\n" + VALID, encoding="utf-8")
    invoke(app, c, "check")
    for profile in [(), ("--debug",)]:
        invoke(app, c, "build", *profile)
        image = exe.parent / "debug" / exe.name if profile else exe
        if invoke(app, image).stdout.strip() != "copied message":
            raise RuntimeError(profile)
    if invoke(app, c, "run").stdout.strip() != "copied message":
        raise RuntimeError("unexpected CLI output")
    published = PublishedProject(app, c, exe)
    for i, (program, region) in enumerate(invalid(), 1):
        src.write_text("module region;\n" + program, encoding="utf-8")
        published.reject(i, region)
    published.verify("copied message")
    print("PASS atomic and cleanup project, debug, release and rollback", i, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=["project", "allocations"])
    args = parser.parse_args()
    c = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        if args.only != "allocations":
            project(root, c)
        if args.only != "project":
            source = root / "good.meo"
            source.write_text(VALID, encoding="utf-8")
            audit_allocations(root, c, source, "copied message")
            bad = []
            for i, (program, _) in enumerate(invalid()):
                path = root / f"reject{i}.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, source, *bad)
