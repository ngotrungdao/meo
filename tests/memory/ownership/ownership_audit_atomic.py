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
class State { static bool started = false; }
int64 spin() {
    int64 pollsValue = 0;
    while (pollsValue < 2000) { pollsValue = pollsValue + 1; }
    if (State.started) { throw Wrong(); }
    return pollsValue;
}
class Base {
    embed Task<void> jobChild;
    constructor() {
        this.jobChild = async { State.started = true; yield(); };
        spin();
    }
}
class Child extends Base {
    int64 countValue = spin();
    constructor(Action fnValue) {
        super();
        fnValue();
        unsafe { if (field_opens() != 0) { throw Wrong(); } }
    }
}
class Item {
    int64 nValue;
    constructor(int64 nValue) { this.nValue = nValue; }
}
void launch() { own Isolate<void> childOwner = isolate {}; }
void main() {
    State.started = false;
    own Child childOwner = new Child(safe);
    await childOwner.jobChild;
    if (!State.started || childOwner.countValue != 2000) { throw Wrong(); }
    weak Item emptyView;
    own Item copyOwner = new Item.copy(emptyView) ?? new Item(argument());
    try {
        if (copyOwner.nValue != 42) { throw Wrong(); }
    } finally {
        unsafe { if (field_opens() != 0) { throw Wrong(); } }
        launch();
    }
}
"""


def invalid():
    yield "class Bad { constructor() { yield(); } }\nvoid main() {}\n", "yield is not allowed in constructors", 1
    yield ("class Bad { constructor() { own Task<void> task = async {}; await task; } }\n"
           "void main() {}\n", "await is not allowed in constructors", 1)
    yield ("class Bad { constructor() { own Isolate<void> childOwner = isolate {}; } }\n"
           "void main() {}\n", "isolate creation is not allowed in constructors", 1)
    # A helper may have both effects. The native call alone is legal here.
    yield ("""extern "C" int64 field_opens();
void mixed() { own Isolate<void> childOwner = isolate {}; unsafe { field_opens(); } }
class Bad { constructor() { mixed(); } }
void main() { own Bad badOwner = new Bad(); }
""", "reaches isolate creation and is not allowed in constructors", 3)
    for operation, effect in (
        ("yield();", "may suspend via 'yield'"),
        ("own Isolate<void> childOwner = isolate {};", "reaches isolate creation"),
    ):
        prefix = f"void work() {{ {operation} }}\n"
        for declarations, constructor, use in (
            ("", "class Bad { constructor() { work(); } }", "own Bad badOwner = new Bad();"),
            ("", "class Bad<T : value> { constructor() { work(); } }", "own Bad<int64> badOwner = new Bad<int64>();"),
            ("int64 init() { work(); return 0; }", "class Bad { int64 fieldValue = init(); }",
             "own Bad badOwner = new Bad();"),
            ("int64 init() { work(); return 0; }\nclass Base { constructor(int64 nValue) {} }",
             "class Bad extends Base { constructor() { super(init()); } }", "own Bad badOwner = new Bad();"),
            ("alias Action = void Function();", "class Bad { constructor(Action fnValue) { fnValue(); } }",
             "own Bad badOwner = new Bad(work);"),
            ("class Base { virtual void run() {} }\nclass Child extends Base { override void run() { work(); } }",
             "class Bad { constructor() { own Base workerOwner = new Child(); workerOwner.run(); } }",
             "own Bad badOwner = new Bad();"),
            ("", "class Bad { constructor() { work(); } }", "weak Bad emptyView; own Bad badOwner = new Bad.copy(emptyView) ?? new Bad();"),
        ):
            start = prefix + declarations + "\n"
            program = start + constructor + "\nvoid main() { " + use + " }\n"
            yield program, effect + " and is not allowed in constructors", start.count("\n") + 1
        for body in ("", "constructor() {}", "constructor() { super(); }"):
            program = prefix + "class Base { constructor() { work(); } }\n"
            program += "class Child extends Base { " + body + " }\nvoid main() { own Child childOwner = new Child(); }\n"
            yield program, effect + " and is not allowed in constructors", 2
        for declarations, setup, call in (
            ("void helper() { work(); }", "", "helper();"),
            ("void helper<T : value>(T nValue) { work(); }", "", "helper<int64>(1);"),
            ("alias Action = void Function();\nvoid invoke(Action fnValue) { fnValue(); }",
             "", "invoke(work);"),
            ("class Base { virtual void run() {} }\nclass Child extends Base { override void run() { work(); } }",
             "own Base workerOwner = new Child();", "workerOwner.run();"),
            ("class Item { constructor(int64 nValue) {} }\nint64 argument() { work(); return 1; }",
             "weak Item emptyView;", "own Item copyOwner = new Item.copy(emptyView) ?? new Item(argument());"),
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
