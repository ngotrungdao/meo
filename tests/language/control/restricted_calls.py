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
    void run(Action v_fn) { v_fn(); }
}
int64 argument() { yield(); return 1; }
class Base { constructor() {} }
class Implicit extends Base { constructor(int64 v_n) {} }
class Explicit extends Base { constructor(int64 v_n) { super(); } }
class Plain extends Base {}
interface Work { void execute(); }
class Slow implements Work { void execute() { yield(); } }
class Worker { virtual void finish() {} }
class Delayed extends Worker { override void finish() { yield(); } }
class Box {
    Action v_job;
    void install() { this?.v_job = pause; }
}
void generic<T : value>(T v_x) { yield(); }
"""
VALID = DECL + """
void main() {
    Channel<string> s_q = new Channel<string>(1, 128);
    Sender<string> v_tx = s_q.sender();
    Receiver<string> v_rx = s_q.receiver();
    Mode v_mode = Mode.Ready;
    Worker s_worker = new Worker();
    Action v_bound = s_worker.finish;
    Task<void> s_peer = async { yield(); };
    atomic {
        Plain s_plain = new Plain();
        v_bound();
        v_mode.run(safe);
        v_tx.trySend("copied" + " message");
    }
    try {
        v_mode.waitHere();
        Implicit s_ok = new Implicit(argument());
        Explicit s_other = new Explicit(argument());
    } finally {
        ReceiveResult<string> v_msg = v_rx.tryReceive();
        if (v_msg.status == ChannelStatus.Received) { print(v_msg.value); }
        v_mode.run(safe);
        v_bound();
    }
    await s_peer;
}
"""
CASES = [
    ("", "yield();"),
    ("Mode v_mode = Mode.Ready;", "v_mode.waitHere();"),
    ("Mode v_mode = Mode.Ready;", "v_mode.run(pause);"),
    ("", "Implicit s_box = new Implicit(argument());"),
    ("", "Explicit s_box = new Explicit(argument());"),
    ("Implicit w_empty;", "Implicit s_box = new Implicit.copy(w_empty) ?? new Implicit(argument());"),
    ("Slow s_slow = new Slow(); Work w_view = s_slow;", "w_view?.execute();"),
    ("", "generic<int64>(7);"),
    ("Worker s_worker = new Delayed(); Action v_bound = s_worker.finish;", "v_bound();"),
    ("Box s_box = new Box(); s_box.v_job = safe; s_box.install(); Action v_copy = s_box.v_job;", "v_copy();"),
    ("Box s_box = new Box(); s_box.v_job = safe; Action v_set = s_box.install; v_set(); Action v_copy = s_box.v_job;", "v_copy();"),
]


def invalid():
    for setup, call in CASES:
        for region in ("atomic", "finally"):
            start = "atomic" if region == "atomic" else "try {} finally"
            for peer in ("", "Task<void> s_peer = async { yield(); };"):
                yield DECL + f"void main() {{\n    {peer}\n    {setup}\n    {start} {{\n        {call}\n    }}\n}}\n", region
    yield DECL + """void use(NativeBuffer w_output) {
    Mode v_mode = Mode.Ready;
    v_mode.waitHere();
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
