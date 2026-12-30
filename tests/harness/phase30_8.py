"""Phase 30.8. Structural copy policy and boundary record costs."""
import argparse
from pathlib import Path
import re
import tempfile

from phase28c import invoke
from phase29 import audit_allocations, audit_compiler_cleanup

FIX = Path(__file__).resolve().parents[1] / "fixtures"
VALID = FIX / "phase30_8.meo"
PROJECT = VALID.read_text(encoding="utf-8")
EXPECTED = "42\ntrue\ntrue\ntrue\nexact\nnested\nnote"


def invalid():
    for decl, name in [
        ("noncopyable class Key { final int64 _v_id; constructor() { this._v_id = 42; } }", "Key"),
        ("noncopyable class Key {} class Child extends Key {}", "Child"),
        ("abstract noncopyable class Key {} class Child extends Key {}", "Child"),
        ("noncopyable abstract class Key {} class Child extends Key {}", "Child"),
        ("noncopyable class Key {} class Box { Key e_id; } class Outer { Box e_box; }", "Outer"),
        ("noncopyable class Key<T : value> { T v_id; }", "Key<int64>"),
        ("noncopyable class Key<T : value> { T v_id; } class Child extends Key<int64> {}", "Child"),
        ("noncopyable class Key {} class Box<T : value> { Key e_id; T v_n; }", "Box<int64>"),
    ]:
        yield (decl + f"\nvoid main() {{ {name} s_a = new {name}();\n"
               f"    {name} w_a = s_a; {name} s_b = new {name}.copy(w_a) ?? new {name}(); }}", "is noncopyable")
    yield """noncopyable class Key {}
void main() {
    Key w_key;
    Key s_b = new Key.copy(w_key) ?? new Key();
}""", "is noncopyable"
    for method in ("Job get() { return Job(1); }", "void put(Job v_job) {}",
                   "void make() { Job v_job = Job(1); }"):
        yield ("record Job { int64 v_slot; }\nclass Request { " + method +
               " }\nvoid main() { Channel<Job> s_jobs = new Channel<Job>(1, 4096); }",
               "cannot be used inside a class")


BATCH = """record Batch {
    Map<string, embed List<embed Set<string>>> e_groups;
}
void main() {
    Channel<Batch> s_queue = new Channel<Batch>(1, 65536);
    Batch v_data = Batch(new Map<string, embed List<embed Set<string>>>());
    v_data.e_groups?.insert("team", new List<embed Set<string>>());
    v_data.e_groups?.["team"]?.add(new Set<string>());
    Set<string> w_tags = v_data.e_groups?.["team"]?.[0];
    w_tags?.add("red" + " tag");
"""


def measure(root, compiler):
    # Keep the original and all copies live together, without a send or receive.
    notes = FIX.parents[1] / "packages/notes/src/notes/api.meo"
    snapshot = next(line for line in notes.read_text(encoding="utf-8").splitlines()
                    if line.startswith("public record Snapshot "))
    setup = snapshot + """
void main() {
    Channel<Snapshot> s_queue = new Channel<Snapshot>(1, 4096);
    Snapshot v_data = Snapshot(false, 1, 3, "latest" + " note", "draft" + " text");
"""
    for name, header in (("Snapshot", setup), ("Batch", BATCH)):
        measure_copies(root, compiler, name, header)


def measure_copies(root, compiler, name, header):
    for count in (0, 1, 4):
        path = root / "cost.meo"
        copies = "".join(f"    {name} v_copy{i} = v_data;\n" for i in range(count))
        path.write_text(header + copies + "    s_queue.close();\n}\n", encoding="utf-8")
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
        "module tickets; public noncopyable class Key { final int64 _v_id; constructor() { this._v_id = 42; } }\n")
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
    saved = exe.read_bytes()
    external = """void main() {
    tickets.Key s_a = new tickets.Key();
    tickets.Key w_a = s_a;
    tickets.Key s_b = new tickets.Key.copy(w_a) ?? new tickets.Key();
}"""
    for i, (program, message) in enumerate([*invalid(), (external, "is noncopyable")], 1):
        src.write_text(prefix + program, encoding="utf-8")
        for command in ("check", "build"):
            try:
                p = invoke(app, c, command, status=1)
            except RuntimeError as exc:
                raise RuntimeError((i, command, program)) from exc
            if (message not in p.stderr or not re.search(r"main\.meo:\d+:", p.stderr) or
                    "input.c:" in p.stderr or exe.read_bytes() != saved):
                raise RuntimeError((i, program, p))
    if invoke(app, exe).stdout.strip() != EXPECTED:
        raise RuntimeError("failed builds corrupted the last good executable")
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
