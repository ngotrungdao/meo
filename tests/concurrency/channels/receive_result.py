"""ReceiveResult project, diagnostics, rollback and tracked message copies."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

PROGRAM = """import std.console { print };
record Message { string v_text; List<string> e_items; }
void main() {
    Channel<Message> s_q = new Channel<Message>(1, 4096);
    Sender<Message> v_tx = s_q.sender();
    Receiver<Message> v_rx = s_q.receiver();
    atomic {
        ReceiveResult<Message> v_empty = v_rx.tryReceive();
        print(v_empty.status == ChannelStatus.Empty);
    }
    Message v_sent = Message("hello", new List<string>());
    v_sent.e_items?.add("snapshot");
    v_tx.send(v_sent);
    v_sent.e_items?.clear();
    s_q.close();
    final ReceiveResult<Message> v_read = v_rx.receive();
    if (v_read.status == ChannelStatus.Received) {
        final Message v_copy = v_read.value;
        print(v_copy.v_text);
        print(v_copy.e_items?.[0] ?? "failed");
    }
    ReceiveResult<Message> v_closed = v_rx.receive();
    print(v_closed.status == ChannelStatus.Closed);
    Receiver<int64?> v_stale;
    {
        Channel<int64?> s_values = new Channel<int64?>(1, 128);
        Sender<int64?> v_send = s_values.sender();
        v_stale = s_values.receiver();
        int64? v_null = null;
        v_send.trySend(v_null);
        ReceiveResult<int64?> v_optional = v_stale.tryReceive();
        switch (v_optional.status) {
            case ChannelStatus.Received:
                int64? v_payload = v_optional.value;
                print(v_payload == null);
            default: print(false);
        }
    }
    ReceiveResult<int64?> v_gone = v_stale.tryReceive();
    print(v_gone.status == ChannelStatus.Expired);
}
"""
EXPECTED = "true\nhello\nsnapshot\ntrue\ntrue\ntrue"
BAD = [
    ("v_rx.send(1);", "invalid operation 'send' for receiver endpoint"),
    ("v_rx.receive(v_fixed);", "no arguments"),
    ("v_rx.tryReceive(v_fixed);", "no arguments"),
    ("print(v_first.value);", "before reading value"),
    ("if (v_first.status != ChannelStatus.Received) { print(v_first.value); }", "before reading value"),
    ("if (v_first.status == ChannelStatus.Received) { print(v_second.value); }", "before reading value"),
    ("if (v_first.status == ChannelStatus.Empty) { print(v_first.value); }", "before reading value"),
    ("if (v_first.status == ChannelStatus.Received || v_second.status == ChannelStatus.Received) { print(v_first.value); }", "before reading value"),
    ("Task<void> s_task = async { print(v_first.status == ChannelStatus.Empty); };", "cannot capture ReceiveResult"),
    ("v_first.status = ChannelStatus.Received;", "final"),
    ("v_first = v_second;", "final"),
    ("if (v_first.status == ChannelStatus.Received) { v_first.value = 2; }", "final"),
    ("atomic { v_rx.receive(); }", "atomic"),
    ("try {} finally { v_rx.receive(); }", "finally"),
    ("if (v_first.status == ChannelStatus.Received) { print(v_first.value); } print(v_first.value);", "before reading value"),
]


def project(root, c):
    invoke(root, c, "create", "cli", "delivery")
    app = root / "delivery"
    src = app / "src/delivery/main.meo"
    src.write_text("module delivery;\n" + PROGRAM, encoding="utf-8")
    invoke(app, c, "check")
    binary = app / "build" / ("delivery" + c.suffix)
    for args in [(), ("--debug",)]:
        invoke(app, c, "build", *args)
        image = binary.parent / "debug" / binary.name if args else binary
        if invoke(app, image).stdout.strip() != EXPECTED:
            raise RuntimeError("unexpected receive result")
    if invoke(app, c, "run").stdout.strip() != EXPECTED:
        raise RuntimeError("unexpected project output")
    published = PublishedProject(app, c, binary)
    for code, diagnostic in BAD:
        src.write_text("""module delivery;
import std.console { print };
void main() {
    Channel<int64> s_q = new Channel<int64>(1, 128);
    Receiver<int64> v_rx = s_q.receiver();
    final int64 v_fixed = 1;
    ReceiveResult<int64> v_first = v_rx.tryReceive();
    ReceiveResult<int64> v_second = v_rx.tryReceive();
    """ + code + "\n}\n", encoding="utf-8")
        published.reject(code, diagnostic)
    published.verify(EXPECTED)
    print("PASS receive project and rollback", len(BAD), flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=["project", "allocations"])
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        work = Path(directory)
        if args.only != "allocations":
            project(work, compiler)
        if args.only == "project":
            raise SystemExit(0)
        source = work / "receive.meo"
        source.write_text(PROGRAM, encoding="utf-8")
        audit_allocations(work, compiler, source, EXPECTED)
        rejected = []
        for i, text in enumerate([
            PROGRAM.replace("v_rx.receive()", "v_rx.receive(v_sent)", 1),
            PROGRAM.replace("v_read.status == ChannelStatus.Received", "true"),
            PROGRAM.replace("v_tx.send(v_sent);", "v_empty.status = ChannelStatus.Received;"),
        ]):
            path = work / f"invalid-{i}.meo"
            path.write_text(text, encoding="utf-8")
            rejected.append(path)
        audit_compiler_cleanup(work, compiler, source, *rejected)
