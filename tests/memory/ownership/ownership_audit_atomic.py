"""Nested atomic exits, cancellation, effect propagation and physical release counts."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import shutil
import tempfile

from tests.support.project import invoke
from tests.interop.resources.permanent_fields import FIX, HERE, allocations
from tests.support.allocations import audit_compiler_cleanup
from tests.support.rollback import PublishedProject


VALID = (FIX / "memory/ownership/runtime/phase31_atomic.meo").read_text(encoding="utf-8")
# Construction arguments are evaluated by the caller. Ordinary cleanup permits
# both isolate creation and native calls that lack an atomic_safe promise.
ALLOWED = """extern "C" int64 field_opens();
exception Wrong {}
int64 argument() { yield(); return 42; }
alias Action = void Function();
void safe() {}
class State { static bool v_started = false; }
int64 spin() {
    int64 v_polls = 0;
    while (v_polls < 2000) { v_polls = v_polls + 1; }
    if (State.v_started) { throw Wrong(); }
    return v_polls;
}
class Base {
    Task<void> e_job;
    constructor() {
        this.e_job = async { State.v_started = true; yield(); };
        spin();
    }
}
class Child extends Base {
    int64 v_count = spin();
    constructor(Action v_fn) {
        super();
        v_fn();
        unsafe { if (field_opens() != 0) { throw Wrong(); } }
    }
}
class Item {
    int64 v_n;
    constructor(int64 v_n) { this.v_n = v_n; }
}
void launch() { Isolate<void> s_child = isolate {}; }
void main() {
    State.v_started = false;
    Child s_child = new Child(safe);
    await s_child.e_job;
    if (!State.v_started || s_child.v_count != 2000) { throw Wrong(); }
    Item w_empty;
    Item s_copy = new Item.copy(w_empty) ?? new Item(argument());
    try {
        if (s_copy.v_n != 42) { throw Wrong(); }
    } finally {
        unsafe { if (field_opens() != 0) { throw Wrong(); } }
        launch();
    }
}
"""


def invalid():
    yield "class Bad { constructor() { yield(); } }\nvoid main() {}\n", "yield is not allowed in constructors", 1
    yield ("class Bad { constructor() { Task<void> s_task = async {}; await s_task; } }\n"
           "void main() {}\n", "await is not allowed in constructors", 1)
    yield ("class Bad { constructor() { Isolate<void> s_child = isolate {}; } }\n"
           "void main() {}\n", "isolate creation is not allowed in constructors", 1)
    # A helper may have both effects. The native call alone is legal here.
    yield ("""extern "C" int64 field_opens();
void mixed() { Isolate<void> s_child = isolate {}; unsafe { field_opens(); } }
class Bad { constructor() { mixed(); } }
void main() { Bad s_bad = new Bad(); }
""", "reaches isolate creation and is not allowed in constructors", 3)
    for operation, effect in (
        ("yield();", "may suspend via 'yield'"),
        ("Isolate<void> s_child = isolate {};", "reaches isolate creation"),
    ):
        prefix = f"void work() {{ {operation} }}\n"
        for declarations, constructor, use in (
            ("", "class Bad { constructor() { work(); } }", "Bad s_bad = new Bad();"),
            ("", "class Bad<T : value> { constructor() { work(); } }", "Bad<int64> s_bad = new Bad<int64>();"),
            ("int64 init() { work(); return 0; }", "class Bad { int64 v_field = init(); }",
             "Bad s_bad = new Bad();"),
            ("int64 init() { work(); return 0; }\nclass Base { constructor(int64 v_n) {} }",
             "class Bad extends Base { constructor() { super(init()); } }", "Bad s_bad = new Bad();"),
            ("alias Action = void Function();", "class Bad { constructor(Action v_fn) { v_fn(); } }",
             "Bad s_bad = new Bad(work);"),
            ("class Base { virtual void run() {} }\nclass Child extends Base { override void run() { work(); } }",
             "class Bad { constructor() { Base s_worker = new Child(); s_worker.run(); } }",
             "Bad s_bad = new Bad();"),
            ("", "class Bad { constructor() { work(); } }", "Bad w_empty; Bad s_bad = new Bad.copy(w_empty) ?? new Bad();"),
        ):
            start = prefix + declarations + "\n"
            program = start + constructor + "\nvoid main() { " + use + " }\n"
            yield program, effect + " and is not allowed in constructors", start.count("\n") + 1
        for body in ("", "constructor() {}", "constructor() { super(); }"):
            program = prefix + "class Base { constructor() { work(); } }\n"
            program += "class Child extends Base { " + body + " }\nvoid main() { Child s_child = new Child(); }\n"
            yield program, effect + " and is not allowed in constructors", 2
        for declarations, setup, call in (
            ("void helper() { work(); }", "", "helper();"),
            ("void helper<T : value>(T v_n) { work(); }", "", "helper<int64>(1);"),
            ("alias Action = void Function();\nvoid invoke(Action v_fn) { v_fn(); }",
             "", "invoke(work);"),
            ("class Base { virtual void run() {} }\nclass Child extends Base { override void run() { work(); } }",
             "Base s_worker = new Child();", "s_worker.run();"),
            ("class Item { constructor(int64 v_n) {} }\nint64 argument() { work(); return 1; }",
             "Item w_empty;", "Item s_copy = new Item.copy(w_empty) ?? new Item(argument());"),
        ):
            start = prefix + declarations + "\nvoid main() {\n    " + setup + "\n    atomic {\n"
            program = start + "        " + call + "\n    }\n}\n"
            yield program, effect + " and is not allowed in atomic blocks", start.count("\n") + 1


def project(root, compiler):
    invoke(root, compiler, "create", "cli", "regions")
    app = root / "regions"
    src = app / "src/regions/main.meo"
    exe = app / "build" / ("regions" + compiler.suffix)
    shutil.copyfile(HERE / "provider.c", app / "provider.c")
    with (app / "meo.toml").open("a", encoding="utf-8") as manifest:
        manifest.write('\n[native]\nsource = "provider.c"\n')
    for source in (ALLOWED, VALID):
        src.write_text("module regions;\n" + source, encoding="utf-8")
        invoke(app, compiler, "check")
        invoke(app, compiler, "build")
        invoke(app, compiler, "build", "--debug")
        for command in ((exe,), (exe.parent / "debug" / exe.name,), (compiler, "run")):
            result = invoke(app, *command)
            if result.stdout.strip() or "unobserved" in result.stderr:
                raise RuntimeError(result)
    published = PublishedProject(app, compiler, exe)
    for i, (program, message, line) in enumerate(invalid(), 1):
        src.write_text("module regions;\n" + program, encoding="utf-8")
        published.reject(i, message, line + 1)
    published.verify("")
    print(f"PASS nested atomic exits, cancellation, deferred task, {i} rejections and rollback", flush=True)


def audit(root, compiler):
    # The provider tracks each acquisition separately and aborts on a duplicate drop.
    allocations(root, compiler, case=(VALID, 11))
    valid = root / "good.native.meo"
    valid.write_text(VALID, encoding="utf-8")
    bad = []
    for i, (program, _, _) in enumerate(invalid()):
        path = root / f"reject{i}.native.meo"
        path.write_text(program, encoding="utf-8")
        bad.append(path)
    audit_compiler_cleanup(root, compiler, valid, *bad)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", choices=("project", "allocations"))
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="meo-atomic-") as folder:
        root = Path(folder).resolve()
        if args.only != "allocations":
            project(root, compiler)
        if args.only != "project":
            audit(root, compiler)
