"""Phase 30.8. Structural copy policy and boundary record costs."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import tempfile

from tests.support.project import invoke
from tests.support.rollback import PublishedProject
from tests.support.allocations import audit_allocations, audit_compiler_cleanup

FIX = TESTS
VALID = FIX / "language/records/runtime/phase30_8.meo"
PROJECT = VALID.read_text(encoding="utf-8")
EXPECTED = "42\ntrue\ntrue\ntrue\nexact\nnested\nnote"


def invalid():
    for decl, name in [
        ("noncopyable class Key { final int64 _id; constructor() { this._id = 42; } }", "Key"),
        ("noncopyable class Key {} class Child extends Key {}", "Child"),
        ("abstract noncopyable class Key {} class Child extends Key {}", "Child"),
        ("noncopyable abstract class Key {} class Child extends Key {}", "Child"),
        ("noncopyable class Key {} class Box { embed Key idChild = new Key(); } class Outer { embed Box box = new Box(); }", "Outer"),
        ("noncopyable class Key<T : value> { T idValue; }", "Key<int64>"),
        ("noncopyable class Key<T : value> { T idValue; } class Child extends Key<int64> {}", "Child"),
        ("noncopyable class Key {} class Box<T : value> { embed Key idChild = new Key(); T nValue; }", "Box<int64>"),
    ]:
        yield (decl + f"\nvoid main() {{ own {name} aOwner = new {name}();\n"
               f"    weak {name} aView = &aOwner; own {name} bOwner = new {name}.copy(aView) ?? new {name}(); }}", "is noncopyable")
    yield """noncopyable class Key {}
void main() {
    weak Key keyView;
    own Key bOwner = new Key.copy(keyView) ?? new Key();
}""", "is noncopyable"
    for method in ("Job get() { return Job(1); }", "void put(Job jobValue) {}",
                   "void make() { Job jobValue = Job(1); }"):
        yield ("record Job { int64 slotValue; }\nclass Request { " + method +
               " }\nvoid main() { own Channel<Job> jobsOwner = new Channel<Job>(1, 4096); }",
               "cannot be used inside a class")


BATCH = """record Batch {
    embed Map<string, embed List<embed Set<string>>> groups;
}
void main() {
    own Channel<Batch> queue = new Channel<Batch>(1, 65536);
    Batch dataValue = Batch(new Map<string, embed List<embed Set<string>>>());
    dataValue.groups?.insert("team", new List<embed Set<string>>());
    dataValue.groups?.["team"]?.add(new Set<string>());
    weak Set<string> tagsView = dataValue.groups?.["team"]?.[0];
    tagsView?.add("red" + " tag");
"""


def measure(root, compiler):
    # Keep the original and all copies live together, without a send or receive.
    notes = FIX.parent / "meow/packages/notes/src/notes/api.meo"
    snapshot = next(line for line in notes.read_text(encoding="utf-8").splitlines()
                    if line.startswith("public record Snapshot "))
    setup = snapshot + """
void main() {
    own Channel<Snapshot> queue = new Channel<Snapshot>(1, 4096);
    Snapshot dataValue = Snapshot(false, 1, 3, "latest" + " note", "draft" + " text");
"""
    for name, header in (("Snapshot", setup), ("Batch", BATCH)):
        measure_copies(root, compiler, name, header)


def measure_copies(root, compiler, name, header):
    for count in (0, 1, 4):
        path = root / "cost.meo"
        copies = "".join(f"    {name} copyValue{i} = dataValue;\n" for i in range(count))
        path.write_text(header + copies + "    queue.close();\n}\n", encoding="utf-8")
        print(name, "copies", count, flush=True)
        audit_allocations(root, compiler, path, "", sweep=count == 1)


def project(root, c):
    invoke(root, c, "create", "cli", "identity")
    app = root / "identity"
    src = app / "src/identity/main.meo"
    exe = app / "build" / ("identity" + c.suffix)
    prefix = "module identity;\n"
    pkg = root / "tickets"
    (pkg / "src/tickets").mkdir(parents=True)
    (pkg / "meo.toml").write_text('[package]\nname="tickets"\nkind="library"\n')
    (pkg / "src/tickets/api.meo").write_text(
        "module tickets; public noncopyable class Key { final int64 _id; constructor() { this._id = 42; } }\n")
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[dependencies]\ntickets={path="../tickets"}\n')
    prefix += "import tickets;\n"
    src.write_text(prefix + PROJECT, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
        p = invoke(app, *args)
        if p.stdout.strip() != EXPECTED:
            raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    external = """void main() {
    own tickets.Key aOwner = new tickets.Key();
    weak tickets.Key aView = &aOwner;
    own tickets.Key bOwner = new tickets.Key.copy(aView) ?? new tickets.Key();
}"""
    for i, (program, message) in enumerate([*invalid(), (external, "is noncopyable")], 1):
        src.write_text(prefix + program, encoding="utf-8")
        published.reject(i, message)
    published.verify(EXPECTED)
    print("PASS class copy policy, conversion boundaries and rollback", i, flush=True)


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
            audit_allocations(root, c, VALID, EXPECTED)
            measure(root, c)
            bad = []
            for i, (program, _) in enumerate(invalid()):
                path = root / f"reject{i}.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, VALID, *bad)
