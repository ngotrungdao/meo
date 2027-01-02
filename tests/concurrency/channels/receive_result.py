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
record Reading { bool present; int64 number; }
record Message { string textValue2; embed List<string> itemsChild; }
void main() {
    own Channel<Message> q = new Channel<Message>(1, 4096);
    Sender<Message> tx = q.sender();
    Receiver<Message> rx = q.receiver();
    atomic {
        ReceiveResult<Message> emptyValue = rx.tryReceive();
        print(emptyValue.status == ChannelStatus.Empty);
    }
    Message sent = Message("hello", new List<string>());
    sent.itemsChild?.add("snapshot");
    tx.send(sent);
    sent.itemsChild?.clear();
    q.close();
    final ReceiveResult<Message> readValue = rx.receive();
    if (readValue.status == ChannelStatus.Received) {
        final Message copyValue = readValue.value;
        print(copyValue.textValue2);
        print(copyValue.itemsChild?.[0] ?? "failed");
    }
    ReceiveResult<Message> closedValue = rx.receive();
    print(closedValue.status == ChannelStatus.Closed);
    Receiver<Reading> stale;
    {
        own Channel<Reading> valuesOwner = new Channel<Reading>(1, 128);
        Sender<Reading> sendValue = valuesOwner.sender();
        stale = valuesOwner.receiver();
        Reading nullValue = Reading(false, 0);
        sendValue.trySend(nullValue);
        ReceiveResult<Reading> optionalValue = stale.tryReceive();
        switch (optionalValue.status) {
            case ChannelStatus.Received:
                Reading payload = optionalValue.value;
                print(!payload.present);
            default: print(false);
        }
    }
    ReceiveResult<Reading> gone = stale.tryReceive();
    print(gone.status == ChannelStatus.Expired);
}
"""
EXPECTED = "true\nhello\nsnapshot\ntrue\ntrue\ntrue"
BAD = [
    ("rx.send(1);", "invalid operation 'send' for receiver endpoint"),
    ("rx.receive(fixed);", "no arguments"),
    ("rx.tryReceive(fixed);", "no arguments"),
    ("print(firstValue.value);", "before reading value"),
    ("if (firstValue.status != ChannelStatus.Received) { print(firstValue.value); }", "before reading value"),
    ("if (firstValue.status == ChannelStatus.Received) { print(secondValue.value); }", "before reading value"),
    ("if (firstValue.status == ChannelStatus.Empty) { print(firstValue.value); }", "before reading value"),
    ("if (firstValue.status == ChannelStatus.Received || secondValue.status == ChannelStatus.Received) { print(firstValue.value); }", "before reading value"),
    ("own Task<void> task = async { print(firstValue.status == ChannelStatus.Empty); };", "cannot capture ReceiveResult"),
    ("firstValue.status = ChannelStatus.Received;", "final"),
    ("firstValue = secondValue;", "final"),
    ("if (firstValue.status == ChannelStatus.Received) { firstValue.value = 2; }", "final"),
    ("atomic { rx.receive(); }", "atomic"),
    ("try {} finally { rx.receive(); }", "finally"),
    ("if (firstValue.status == ChannelStatus.Received) { print(firstValue.value); } print(firstValue.value);", "before reading value"),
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
    own Channel<int64> q = new Channel<int64>(1, 128);
    Receiver<int64> rx = q.receiver();
    final int64 fixed = 1;
    ReceiveResult<int64> firstValue = rx.tryReceive();
    ReceiveResult<int64> secondValue = rx.tryReceive();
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
            PROGRAM.replace("rx.receive()", "rx.receive(sent)", 1),
            PROGRAM.replace("readValue.status == ChannelStatus.Received", "true"),
            PROGRAM.replace("tx.send(sent);", "emptyValue.status = ChannelStatus.Received;"),
        ]):
            path = work / f"invalid-{i}.meo"
            path.write_text(text, encoding="utf-8")
            rejected.append(path)
        audit_compiler_cleanup(work, compiler, source, *rejected)
