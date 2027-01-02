"""Phase 30.6. Completion types, isolate-local roots and channel snapshots."""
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
record Batch {
    string labelValue;
    embed Map<string, embed List<embed Set<string>>> groups;
}
void publish(Sender<Batch> tx) {
    Batch dataValue = Batch("queued" + " label", new Map<string, embed List<embed Set<string>>>());
    dataValue.groups?.insert("first", new List<embed Set<string>>());
    dataValue.groups?.["first"]?.add(new Set<string>());
    weak Set<string> tagsView = dataValue.groups?.["first"]?.[0];
    tagsView?.add("original" + " tag");
    tx.send(dataValue);
    tagsView?.clear();
    tagsView?.add("changed");
    dataValue.groups?.clear();
}
string inspect(Receiver<Batch> rx) {
    ReceiveResult<Batch> resultValue = rx.tryReceive();
    if (resultValue.status == ChannelStatus.Received) {
        Batch savedValue = resultValue.value;
        weak Set<string> tagsView = savedValue.groups?.["first"]?.[0];
        if ((tagsView?.count() ?? 0) == 1 && (tagsView?.contains("original tag") ?? false)) {
            return savedValue.labelValue;
        }
    }
    return "missing";
}
"""
SYNC = DECL + """
void main() {
    own Channel<Batch> queue = new Channel<Batch>(2, 65536);
    Sender<Batch> tx = queue.sender();
    Receiver<Batch> rx = queue.receiver();
    publish(tx);
    publish(tx);
    queue.close();
    print(inspect(rx));
}
"""
PROJECT = DECL + """
class State { static own List<string> local = new List<string>(); }
Sender<T> relay<T : message>(Sender<T> tx) { return tx; }
void main() {
    State.local.add("parent");
    own Channel<Batch> queue = new Channel<Batch>(1, 65536);
    Sender<Batch> tx = queue.sender();
    Receiver<Batch> rx = queue.receiver();
    own Isolate<string> childOwner = isolate {
        if (State.local.count() != 0) { return "shared"; }
        State.local.add("child");
        publish(tx);
        own Task<string> task = async { yield(); return State.local[0] + " task"; };
        string firstValue = await task;
        firstValue = "changed";
        return await task;
    };
    string copyValue = await childOwner;
    print(copyValue);
    copyValue = "changed";
    print(await childOwner);
    print(State.local.count());
    print(State.local[0]);
    own Isolate<string> readerOwner = isolate { return inspect(rx); };
    print(await readerOwner);
    own Channel<string> textOwner = new Channel<string>(1, 1024);
    Sender<string> writerValue = relay<string>(textOwner.sender());
    Receiver<string> readerValue = textOwner.receiver();
    own Task<void> writer = async { writerValue.trySend("typed"); };
    await writer;
    ReceiveResult<string> messageValue = readerValue.tryReceive();
    if (messageValue.status == ChannelStatus.Received) { print(messageValue.value); }
}
"""
EXPECTED = "child task\nchild task\n1\nparent\nqueued label\ntyped"
QUEUE = """
void main() {
    own Channel<int64> q = new Channel<int64>(1, 128);
    Sender<int64> tx = q.sender();
    Receiver<int64> rx = q.receiver();
"""
CALLABLE = "alias Read = int64 Function();\n"
NATIVE = """extern "C" struct Address { NativePtr ptr as "ptr"; }
extern "C" struct Nested { Address addressValue as "address"; }
"""
TASK = "task result must be a value without object references"
ISOLATE = "isolate result must be a plain value or string"
STORAGE = "only value or embedded collection elements"


def invalid():
    for stmt, error in [
        ("tx.receive();", "invalid operation 'receive' for sender"),
        ("rx.trySend(1);", "invalid operation 'trySend' for receiver"),
        ("tx.trySend();", "one positional argument"),
        ("tx.send(1, 2);", "one positional argument"),
        ('tx.trySend("bad");', "expected int64"),
        ("tx.send(rx);", "expected int64"),
        ("tx.trySend(null);", "cannot assign null to int64"),
        ("tx.send(q);", "strong owner"),
        ("q.sender(1);", "no arguments"),
        ("q.send(1);", "no arguments"),
        ("own Task<Sender<int64>> aOwner = async { return tx; };", TASK),
        ("own Isolate<Receiver<int64>> bOwner = isolate { return rx; };", ISOLATE),
        ("own Isolate<void> badOwner = isolate { q.close(); };", "isolate capture"),
        ("ReceiveResult<int64> itemValue = rx.tryReceive(); own Task<void> badOwner = async { ChannelStatus s = itemValue.status; };",
         "cannot capture ReceiveResult"),
    ]:
        yield QUEUE + "    " + stmt + "\n}", error
    for declaration, error in [
        (CALLABLE + "void bad(weak Task<Read> taskView) {}", TASK),
        (CALLABLE + "void bad(weak Isolate<Read> taskView) {}", ISOLATE),
        (CALLABLE + "record Bad { embed Map<string, embed List<Read>> refsChild; }", STORAGE),
        ("record Bad { embed Map<string, embed List<Sender<int64>>> refsChild; }", STORAGE),
        ("record Bad { embed Map<Receiver<int64>, string> mapChild; }", STORAGE),
        ("class Cell {} record Bad { embed List<weak Cell> itemsChild; }", STORAGE),
        ("record Row { int64 nValue; } void f(weak Task<Row> taskView) {}", "cannot be a task or isolate result"),
        ("record Row { int64 nValue; } void f(weak Isolate<Row> taskView) {}", "cannot be a task or isolate result"),
        (NATIVE + "void f(weak Task<Nested> taskView) {}", TASK),
        (NATIVE + "void f(weak Isolate<Nested> taskView) {}", ISOLATE),
    ]:
        yield declaration + "\nvoid main() {}", error
    for launch, kind in [("async", "Task"), ("isolate", "Isolate")]:
        yield """record Row { int64 nValue; }
void use(Sender<Row> tx) {}
void main() {
    own Map<string, embed List<Row>> rowsOwner = new Map<string, embed List<Row>>();
    weak Map<string, embed List<Row>> rowsView = &rowsOwner;
    own """ + kind + "<void> badOwner = " + launch + " { rowsView?.clear(); }; }", "cannot be captured"
    yield CALLABLE + "void main() { Read f; own Isolate<void> badOwner = isolate { f(); }; }", "isolate capture"
    for record in ("Address", "Nested", "Nested?"):
        error = "nullable value types were removed" if record.endswith("?") else "containing a native pointer"
        yield NATIVE + f"void main() {{ {record} xValue; own Task<void> t = async {{ {record} copyValue = xValue; }}; }}", error
        yield NATIVE + CALLABLE + f"void main() {{ {record} xValue; own Read fnOwner = () {{ {record} copyValue = xValue; return 1; }}; }}", error
    yield NATIVE + "void main() { Nested dataValue; own Isolate<void> badOwner = isolate { Nested copyValue = dataValue; }; }", "isolate capture"
    yield "void f<T : message>() {} void main() { f<Sender<int64>>(); }", "channel messages require values"
    yield "T id<T : value>(T xValue) { return xValue; }" + QUEUE + """
    own Isolate<Receiver<int64>> badOwner = isolate { return id<Receiver<int64>>(rx); };
}""", ISOLATE


def project(root, c):
    invoke(root, c, "create", "cli", "messages")
    app = root / "messages"
    src = app / "src/messages/main.meo"
    exe = app / "build" / ("messages" + c.suffix)
    prefix = "module messages;\n"
    src.write_text(prefix + PROJECT, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
        p = invoke(app, *args)
        if p.stdout.strip() != EXPECTED:
            raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    for i, (program, message) in enumerate(invalid(), 1):
        src.write_text(prefix + program, encoding="utf-8")
        published.reject(i, message)
    published.verify(EXPECTED)
    print("PASS isolate roots, repeated awaits, snapshots and rollback", i, flush=True)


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
            valid = root / "snapshot.meo"
            valid.write_text(SYNC, encoding="utf-8")
            audit_allocations(root, c, valid, "queued label")
            bad = []
            for i, (program, _) in enumerate(invalid()):
                suffix = ".native.meo" if 'extern "C"' in program else ".meo"
                path = root / f"reject{i}{suffix}"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, valid, *bad)
