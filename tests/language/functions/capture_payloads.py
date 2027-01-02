"""Phase 30.5. Capture payload snapshots and explicit callable handles."""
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
exception Problem { int64 codeValue; string textValue2; }
alias Read = int64 Function();
alias Label = string Function();
class Holder { embed Read readChild; embed Label label;
    constructor() {
        this.readChild.create(() { return 0; });
        this.label.create(() { return ""; });
    }
}
"""
VALID = DECL + """
void main() {
    own Holder boxOwner = new Holder();
    weak Read later;
    try {
        try { throw Problem(42, "copied" + " text"); }
        catch (Problem errorValue) {
            final int64 codeValue = errorValue.codeValue;
            string textValue2 = errorValue.textValue2;
            boxOwner.label.create(() { return textValue2; });
            own Read readOwner = () { return codeValue; };
            weak Read readView = readOwner;
            boxOwner.readChild.create(() { return readView() ?? -1; });
            later = boxOwner.readChild;
            print(readOwner());
            print(later() ?? -2);
            rethrow;
        }
    } catch (Problem again) { print(again.codeValue); }
    weak Label labelView = boxOwner.label;
    print(labelView() ?? "lost");
    print(later() ?? -2);
    {
        int64 nValue = 7;
        own Read sourceOwner = () { return nValue; };
        Read handleValue = sourceOwner;
        boxOwner.readChild.create(() { return handleValue() ?? -3; });
        later = boxOwner.readChild;
        print(later() ?? -2);
    }
    print(later() ?? -2);
}
"""
EXPECTED = "42\n42\n42\ncopied text\n-1\n7\n-3"
# Keep the allocation sweep synchronous. The CLI also exercises a real task.
PROJECT = VALID.replace("void main()", "void exercise()") + """
void main() {
    exercise();
    try { throw Problem(19, "task"); }
    catch (Problem errorValue) {
        int64 codeValue = errorValue.codeValue;
        string textValue2 = errorValue.textValue2;
        own Read readOwner = () { return codeValue; };
        weak Read readView = readOwner;
        own Task<void> job = async {
            yield();
            print(textValue2);
            print(readView() ?? -1);
        };
        await job;
    }
}
"""
PROJECT_EXPECTED = EXPECTED + "\ntask\n19"
CAUGHT = DECL + """
void main() {
    own Holder boxOwner = new Holder();
    try { throw Problem(7, "stop"); }
    catch (Problem errorValue) {
"""
OWNED = DECL + """
void main() {
    own Holder boxOwner = new Holder();
    int64 nValue = 7;
    own Read fnOwner = () { return nValue; };
"""


def invalid():
    for body in (
        "own Read badOwner = () {\nreturn errorValue.codeValue; };",
        "boxOwner.label.create(() {\nreturn errorValue.textValue2; });",
        "own Read outerOwner = () { own Read innerOwner = () {\nreturn errorValue.codeValue; }; return innerOwner(); };",
        "own Task<void> job = async {\nprint(errorValue.textValue2); };",
        "own Isolate<void> job = isolate {\nprint(errorValue.codeValue); };",
        "own Read badOwner = () { try { return 0; } finally {\nprint(errorValue.codeValue); } };",
    ):
        yield CAUGHT + body + "\n    }\n}\n", "cannot capture an exception; copy its fields first", CAUGHT.count("\n") + 2
    # The inner closure sees a handler local from its enclosing closure.
    inside = DECL + """
void main() {
    own Read outerOwner = () {
        try { throw Problem(7, "stop"); }
        catch (Problem innerValue) {
            own Read badOwner = () {
                return innerValue.codeValue;
            };
            return badOwner();
        }
    };
}
"""
    yield inside, "cannot capture an exception", inside[:inside.index("return innerValue")].count("\n") + 1
    for body in (
        "own Read badOwner = () {\nreturn fnOwner() ?? -1; };",
        "boxOwner.readChild.create(() {\nreturn fnOwner() ?? -1; });",
        "own Read outerOwner = () { own Read innerOwner = () {\nreturn fnOwner() ?? -1; }; return innerOwner(); };",
        "own Task<void> job = async {\nprint(fnOwner() ?? -1); };",
        "own Read badOwner = () {\nweak Read lateView = fnOwner; return lateView() ?? -1; };",
    ):
        yield OWNED + body + "\n}\n", "cannot capture strong closure owner 'fnOwner'", OWNED.count("\n") + 2


def project(root, c):
    invoke(root, c, "create", "cli", "captures")
    app = root / "captures"
    src = app / "src/captures/main.meo"
    exe = app / "build" / ("captures" + c.suffix)
    prefix = "module captures;\n"
    src.write_text(prefix + PROJECT, encoding="utf-8")
    invoke(app, c, "check")
    invoke(app, c, "build")
    invoke(app, c, "build", "--debug")
    for args in [(exe.parent / "debug" / exe.name,), (c, "run")]:
        p = invoke(app, *args)
        if p.stdout.strip() != PROJECT_EXPECTED:
            raise RuntimeError(p)
    published = PublishedProject(app, c, exe)
    for i, (program, message, line) in enumerate(invalid(), 1):
        src.write_text(prefix + program, encoding="utf-8")
        published.reject(i, message, line + 1)
    published.verify(PROJECT_EXPECTED)
    print("PASS exception captures, callable expiry and rollback", i, flush=True)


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
            valid = root / "good.meo"
            valid.write_text(VALID, encoding="utf-8")
            audit_allocations(root, c, valid, EXPECTED)
            bad = []
            for i, (program, _, _) in enumerate(invalid()):
                path = root / f"reject{i}.meo"
                path.write_text(program, encoding="utf-8")
                bad.append(path)
            audit_compiler_cleanup(root, c, valid, *bad)
