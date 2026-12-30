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
exception Problem { int64 v_code; string v_text; }
alias Read = int64 Function();
alias Label = string Function();
class Holder { Read e_read; Label e_label; }
"""
VALID = DECL + """
void main() {
    Holder s_box = new Holder();
    Read w_later;
    try {
        try { throw Problem(42, "copied" + " text"); }
        catch (Problem v_error) {
            final int64 v_code = v_error.v_code;
            string v_text = v_error.v_text;
            s_box.e_label.create(() { return v_text; });
            Read s_read = () { return v_code; };
            Read w_read = s_read;
            s_box.e_read.create(() { return w_read() ?? -1; });
            w_later = s_box.e_read;
            print(s_read());
            print(w_later() ?? -2);
            rethrow;
        }
    } catch (Problem v_again) { print(v_again.v_code); }
    Label w_label = s_box.e_label;
    print(w_label() ?? "lost");
    print(w_later() ?? -2);
    {
        int64 v_n = 7;
        Read s_source = () { return v_n; };
        Read v_handle = s_source;
        s_box.e_read.create(() { return v_handle() ?? -3; });
        w_later = s_box.e_read;
        print(w_later() ?? -2);
    }
    print(w_later() ?? -2);
}
"""
EXPECTED = "42\n42\n42\ncopied text\n-1\n7\n-3"
# Keep the allocation sweep synchronous. The CLI also exercises a real task.
PROJECT = VALID.replace("void main()", "void exercise()") + """
void main() {
    exercise();
    try { throw Problem(19, "task"); }
    catch (Problem v_error) {
        int64 v_code = v_error.v_code;
        string v_text = v_error.v_text;
        Read s_read = () { return v_code; };
        Read w_read = s_read;
        Task<void> s_job = async {
            yield();
            print(v_text);
            print(w_read() ?? -1);
        };
        await s_job;
    }
}
"""
PROJECT_EXPECTED = EXPECTED + "\ntask\n19"
CAUGHT = DECL + """
void main() {
    Holder s_box = new Holder();
    try { throw Problem(7, "stop"); }
    catch (Problem v_error) {
"""
OWNED = DECL + """
void main() {
    Holder s_box = new Holder();
    int64 v_n = 7;
    Read s_fn = () { return v_n; };
"""


def invalid():
    for body in (
        "Read s_bad = () {\nreturn v_error.v_code; };",
        "s_box.e_label.create(() {\nreturn v_error.v_text; });",
        "Read s_outer = () { Read s_inner = () {\nreturn v_error.v_code; }; return s_inner(); };",
        "Task<void> s_job = async {\nprint(v_error.v_text); };",
        "Isolate<void> s_job = isolate {\nprint(v_error.v_code); };",
        "Read s_bad = () { try { return 0; } finally {\nprint(v_error.v_code); } };",
    ):
        yield CAUGHT + body + "\n    }\n}\n", "cannot capture an exception; copy its fields first", CAUGHT.count("\n") + 2
    # The inner closure sees a handler local from its enclosing closure.
    inside = DECL + """
void main() {
    Read s_outer = () {
        try { throw Problem(7, "stop"); }
        catch (Problem v_inner) {
            Read s_bad = () {
                return v_inner.v_code;
            };
            return s_bad();
        }
    };
}
"""
    yield inside, "cannot capture an exception", inside[:inside.index("return v_inner")].count("\n") + 1
    for body in (
        "Read s_bad = () {\nreturn s_fn() ?? -1; };",
        "s_box.e_read.create(() {\nreturn s_fn() ?? -1; });",
        "Read s_outer = () { Read s_inner = () {\nreturn s_fn() ?? -1; }; return s_inner(); };",
        "Task<void> s_job = async {\nprint(s_fn() ?? -1); };",
        "Read s_bad = () {\nRead w_late = s_fn; return w_late() ?? -1; };",
    ):
        yield OWNED + body + "\n}\n", "cannot capture strong closure owner 's_fn'", OWNED.count("\n") + 2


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
