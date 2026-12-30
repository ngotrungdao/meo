"""Phase 30.6. Completion types, isolate-local roots and channel snapshots."""
import argparse
from pathlib import Path
import re
import tempfile

from phase28c import invoke
from phase29 import audit_allocations, audit_compiler_cleanup

DECL = """import std.console { print };
record Batch {
    string v_label;
    Map<string, embed List<embed Set<string>>> e_groups;
}
void publish(Sender<Batch> v_tx) {
    Batch v_data = Batch("queued" + " label", new Map<string, embed List<embed Set<string>>>());
    v_data.e_groups?.insert("first", new List<embed Set<string>>());
    v_data.e_groups?.["first"]?.add(new Set<string>());
    Set<string> w_tags = v_data.e_groups?.["first"]?.[0];
    w_tags?.add("original" + " tag");
    v_tx.send(v_data);
    w_tags?.clear();
    w_tags?.add("changed");
    v_data.e_groups?.clear();
}
string inspect(Receiver<Batch> v_rx) {
    ReceiveResult<Batch> v_result = v_rx.tryReceive();
    if (v_result.status == ChannelStatus.Received) {
        Batch v_saved = v_result.value;
        Set<string> w_tags = v_saved.e_groups?.["first"]?.[0];
        if ((w_tags?.count() ?? 0) == 1 && (w_tags?.contains("original tag") ?? false)) {
            return v_saved.v_label;
        }
    }
    return "missing";
}
"""
SYNC = DECL + """
void main() {
    Channel<Batch> s_queue = new Channel<Batch>(2, 65536);
    Sender<Batch> v_tx = s_queue.sender();
    Receiver<Batch> v_rx = s_queue.receiver();
    publish(v_tx);
    publish(v_tx);
    s_queue.close();
    print(inspect(v_rx));
}
"""
PROJECT = DECL + """
class State { static List<string> s_local = new List<string>(); }
Sender<T> relay<T : message>(Sender<T> v_tx) { return v_tx; }
void main() {
    State.s_local.add("parent");
    Channel<Batch> s_queue = new Channel<Batch>(1, 65536);
    Sender<Batch> v_tx = s_queue.sender();
    Receiver<Batch> v_rx = s_queue.receiver();
    Isolate<string> s_child = isolate {
        if (State.s_local.count() != 0) { return "shared"; }
        State.s_local.add("child");
        publish(v_tx);
        Task<string> s_task = async { yield(); return State.s_local[0] + " task"; };
        string v_first = await s_task;
        v_first = "changed";
        return await s_task;
    };
    string v_copy = await s_child;
    print(v_copy);
    v_copy = "changed";
    print(await s_child);
    print(State.s_local.count());
    print(State.s_local[0]);
    Isolate<string> s_reader = isolate { return inspect(v_rx); };
    print(await s_reader);
    Channel<string> s_text = new Channel<string>(1, 1024);
    Sender<string> v_writer = relay<string>(s_text.sender());
    Receiver<string> v_reader = s_text.receiver();
    Task<void> s_writer = async { v_writer.trySend("typed"); };
    await s_writer;
    ReceiveResult<string> v_message = v_reader.tryReceive();
    if (v_message.status == ChannelStatus.Received) { print(v_message.value); }
}
"""
EXPECTED = "child task\nchild task\n1\nparent\nqueued label\ntyped"
QUEUE = """
void main() {
    Channel<int64> s_q = new Channel<int64>(1, 128);
    Sender<int64> v_tx = s_q.sender();
    Receiver<int64> v_rx = s_q.receiver();
"""
CALLABLE = "alias Read = int64 Function();\n"
NATIVE = """extern "C" struct Address { NativePtr v_ptr as "ptr"; }
extern "C" struct Nested { Address v_address as "address"; }
"""
TASK = "task result must be a value without object references"
ISOLATE = "isolate result must be a plain value or string"
STORAGE = "only value or embedded collection elements"


def invalid():
    for stmt, error in [
        ("v_tx.receive();", "invalid operation 'receive' for sender"),
        ("v_rx.trySend(1);", "invalid operation 'trySend' for receiver"),
        ("v_tx.trySend();", "one positional argument"),
        ("v_tx.send(1, 2);", "one positional argument"),
        ('v_tx.trySend("bad");', "expected int64"),
        ("v_tx.send(v_rx);", "expected int64"),
        ("v_tx.trySend(null);", "expected int64"),
        ("v_tx.send(s_q);", "strong owner"),
        ("s_q.sender(1);", "no arguments"),
        ("s_q.send(1);", "no arguments"),
        ("Task<Sender<int64>> s_a = async { return v_tx; };", TASK),
        ("Isolate<Receiver<int64>> s_b = isolate { return v_rx; };", ISOLATE),
        ("Isolate<void> s_bad = isolate { s_q.close(); };", "isolate capture"),
        ("ReceiveResult<int64> v_item = v_rx.tryReceive(); Task<void> s_bad = async { ChannelStatus v_s = v_item.status; };",
         "cannot capture ReceiveResult"),
    ]:
        yield QUEUE + "    " + stmt + "\n}", error
    for declaration, error in [
        (CALLABLE + "void bad(Task<Read> w_task) {}", TASK),
        (CALLABLE + "void bad(Isolate<Read> w_task) {}", ISOLATE),
        (CALLABLE + "record Bad { Map<string, embed List<Read>> e_refs; }", STORAGE),
        ("record Bad { Map<string, embed List<Sender<int64>>> e_refs; }", STORAGE),
        ("record Bad { Map<Receiver<int64>, string> e_map; }", STORAGE),
        ("class Cell {} record Bad { List<weak Cell> e_items; }", STORAGE),
        ("record Row { int64 v_n; } void f(Task<Row?> w_task) {}", "cannot be a task or isolate result"),
        ("record Row { int64 v_n; } void f(Isolate<Row> w_task) {}", "cannot be a task or isolate result"),
        (NATIVE + "void f(Task<Nested> w_task) {}", TASK),
        (NATIVE + "void f(Isolate<Nested> w_task) {}", ISOLATE),
    ]:
        yield declaration + "\nvoid main() {}", error
    for launch, kind in [("async", "Task"), ("isolate", "Isolate")]:
        yield """record Row { int64 v_n; }
void use(Sender<Row> v_tx) {}
void main() {
    Map<string, embed List<Row?>> s_rows = new Map<string, embed List<Row?>>();
    Map<string, embed List<Row?>> w_rows = s_rows;
    """ + kind + "<void> s_bad = " + launch + " { w_rows?.clear(); }; }", "cannot be captured"
    yield CALLABLE + "void main() { Read v_f; Isolate<void> s_bad = isolate { v_f(); }; }", "isolate capture"
    for record in ("Address", "Nested", "Nested?"):
        yield NATIVE + f"void main() {{ {record} v_x; Task<void> s_t = async {{ {record} v_copy = v_x; }}; }}", "containing a native pointer"
        yield NATIVE + CALLABLE + f"void main() {{ {record} v_x; Read s_fn = () {{ {record} v_copy = v_x; return 1; }}; }}", "containing a native pointer"
    yield NATIVE + "void main() { Nested v_data; Isolate<void> s_bad = isolate { Nested v_copy = v_data; }; }", "isolate capture"
    yield "void f<T : message>() {} void main() { f<Sender<int64>>(); }", "channel messages require values"
    yield "T id<T : value>(T v_x) { return v_x; }" + QUEUE + """
    Isolate<Receiver<int64>> s_bad = isolate { return id<Receiver<int64>>(v_rx); };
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
    saved = exe.read_bytes()
    for i, (program, message) in enumerate(invalid(), 1):
        src.write_text(prefix + program, encoding="utf-8")
        for command in ("check", "build"):
            try:
                p = invoke(app, c, command, status=1)
            except RuntimeError as exc:
                raise RuntimeError((i, command, program)) from exc
            if (message not in p.stderr or not re.search(r"main\.meo:\d+:", p.stderr) or
                    "input.c:" in p.stderr or exe.read_bytes() != saved):
                raise RuntimeError((i, p))
    if invoke(app, exe).stdout.strip() != EXPECTED:
        raise RuntimeError("failed builds corrupted the last good executable")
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
