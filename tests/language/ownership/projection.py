"""Real projects and allocation sweeps for explicit weak projection."""
import argparse
from pathlib import Path
import sys
import tempfile

if not __package__:
    sys.path.append(str(Path(__file__).resolve().parents[3]))

from tests.support.allocations import audit_allocations, audit_compiler_cleanup
from tests.support.project import invoke, replace_once
from tests.support.rollback import PublishedProject
from scripts.ownership_preview import preview

ROSTER = '''import std.console { print };
class Person {
    string name;
    constructor(string name) { this.name = name; }
}
class Team<T : object> indexed {
    embed List<embed T> members;
    weak T get(int64 index) { return this?.members?.[index]; }
}
weak T first<T : object>(weak List<embed T> items) {
    return items?.[0];
}
void show(weak Person person) { print(person?.name ?? "absent"); }
void main() {
    own Person person = new Person("Ana");
    weak Person observer = &person;
    show(&person);
    show(observer);
    own Team<Person> team = new Team<Person>();
    team.members = new List<embed Person>();
    team.members?.add(new Person("Lin"));
    weak Person saved = team[0];
    show(first(&team.members));
    show(first<Person>(&team.members));
    team.members?.replaceAt(0, new Person("Sam"));
    show(saved);
}
'''

UNWIND = '''import std.console { print };
exception Stop {}
class Person { int64 number = 42; }
class Box { embed Person child; weak Person saved; }
int64 stop() { throw Stop(); }
int64 clear(weak Box box) { box?.child = null; return 1; }
void take(weak Person person, int64 flag) {
    if (flag == 0) { throw Stop(); }
    print(person?.number ?? -1);
}
void remember(weak Box box, weak Person person) { box?.saved = person; }
void main() {
    own Box box = new Box();
    {
        own Person person = new Person();
        remember(&box, &person);
        try { take(&person, stop()); } catch (Stop error) { print(1); }
        try { take(&person, 0); } catch (Stop second) { print(2); }
        print(box.saved?.number ?? -1);
    }
    print(box.saved == null);
    box.child = new Person();
    take(&box.child, clear(&box));
}
'''


def migration_probe(app, compiler, src, prefix):
    # The role comes only from the declaration, even with misleading names.
    spelling = '''import std.console { print };
class w_ { int64 s_number = 7; void e_() {} }
void s_(weak w_ s_alias) { print(s_alias?.s_number ?? -1); }
void main() {
    own w_ w_owner = new w_();
    weak w_ e_alias = &w_owner;
    s_(e_alias);
}
'''
    PublishedProject.publish(app, compiler, src, prefix + spelling, "7")
    legacy = '''import std.console { print };
class Item { int64 v_id = 7; }
void main() {
    // Item s_example = new Item();
    Item s_item = new Item();
    Item w_item = s_item;
    print(w_item?.v_id ?? -1);
    print("Item s_item = new Item();");
}
'''
    old = (prefix + legacy).replace("\n", "\r\n")
    converted, report = preview(old)
    assert report["possible_collisions"]["item"] == ["s_item", "w_item"]
    assert report["legacy_names"] == ["s_item", "v_id", "w_item"]
    assert preview('int64 count; // v_note\nprint("s_text");')[1]["legacy_names"] == []
    assert "weak Item w_item = &s_item;" in converted
    assert "// Item s_example = new Item();" in converted
    assert converted.count("\r\n") == old.count("\r\n")
    assert preview(converted)[0] == converted
    PublishedProject.publish(app, compiler, src, converted.replace("\r\n", "\n"),
                             "7\nItem s_item = new Item();")


def run(root, compiler, quick, debug):
    invoke(root, compiler, "create", "cli", "projection")
    app = root / "projection"
    src = app / "src/projection/main.meo"
    prefix = "module projection;\n"
    migration_probe(app, compiler, src, prefix)
    failures = []
    for number, (body, output) in enumerate([
            (ROSTER, "Ana\nAna\nLin\nLin\nabsent"),
            (UNWIND, "1\n2\n42\ntrue\n-1")]):
        prior = PublishedProject.publish(app, compiler, src, prefix + body, output)
        raw = root / f"good{number}.meo"
        raw.write_text(body, encoding="utf8")
        if not quick:
            audit_allocations(root, compiler, raw, output)
    for label, expr, message in [
            ("owner", "person", "strong"),
            ("weak", "&observer", "'&' requires"),
            ("value", "&person.name", "'&' requires"),
            ("temporary", "&new Person(\"bad\")", "'&' requires"),
            ("index", "&team[0]", "'&' requires")]:
        bad = replace_once(ROSTER, "show(saved);", f"show({expr});")
        src.write_text(prefix + bad, encoding="utf8")
        prior.reject(label, message)
        path = root / f"{label}.meo"
        path.write_text(bad, encoding="utf8")
        failures.append(path)
    dead = ROSTER + 'weak Person dead() { own Person p = new Person("gone"); return &p; }\n'
    src.write_text(prefix + dead, encoding="utf8")
    prior.reject("dead", "expires on return")
    for label, before, after, message in [
            ("implicit", "observer = &person", "observer = person", "requires '&'"),
            ("legacy", "own Person person =", "Person s_person =", "Person"),
            ("static", "class Person {", "class Person { static own Person root = new Person(\"test\"); "
             "static weak Person view = Person.root;", "requires '&'")]:
        src.write_text(prefix + replace_once(ROSTER, before, after), encoding="utf8")
        prior.reject(label, message)
    prior.verify(output)
    from tests.interop.providers.native_analysis_tests import _server, _edit, test_uri
    good = prefix + ROSTER
    src.write_text(good, encoding="utf8")
    uri = test_uri(src)
    with _server(compiler, app, None) as client:
        _edit(client, uri, 1, good)
        _edit(client, uri, 2, replace_once(good, "show(saved);", "show(&observer);"),
              "'&' requires a strong owner or embedded field or directly indexed embedded element", "&observer")
        _edit(client, uri, 3, good)
    if debug:
        from tests.tooling.debugger.debug_stepping_tests import StepSession
        line = good.splitlines().index("    show(&person);") + 1
        session = StepSession(compiler, app, src, line)
        try:
            assert session.frames[0]["line"] == line, session.frames
            session.dap.response(session.dap.send("continue", {"threadId": session.thread}))
            assert session.dap.event("exited", timeout=60)["body"]["exitCode"] == 0
            stdout = "".join(m["body"]["output"] for m in session.dap.history
                             if m.get("event") == "output" and m["body"].get("category") == "stdout")
            assert stdout.split() == ["Ana", "Ana", "Lin", "Lin", "absent"], stdout
        finally:
            session.close()
    if not quick:
        audit_compiler_cleanup(root, compiler, raw, *failures)
    print("PASS weak projection, argument unwind, expiry, rejection and rollback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--quick", action="store_true")
    parser.add_argument("--debug-launches", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-projection-") as d:
        run(Path(d), args.compiler.resolve(strict=True), args.quick, args.debug_launches)
