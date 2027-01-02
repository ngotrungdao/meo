"""Embedded class construction, replacement and rollback in a CLI project."""
from pathlib import Path
import argparse
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from tests.support.project import invoke
from tests.support.rollback import PublishedProject

HEADER = """module children;
import std.console { print };
import std.text;
exception UnexpectedSuccess {}
class Report { int64 score = 7; }
"""
PROGRAM = HEADER + """class Student {
    embed Report report = new Report();
    embed List<embed Report> entries = new List<embed Report>();
}
class Course {
    embed Student student;
    constructor(bool first) {
        if (first) { this.student = new Student(); }
        else { this.student = new Student(); }
    }
}
void main() {
    own Course course = new Course(true);
    weak Course view = &course;
    weak Student s = view?.student;
    weak Report old = s?.report;
    print(old?.score ?? 0);
    s?.report = new Report();
    print(old == null);
    s?.entries?.add(new Report());
    print(s?.entries?.[0]?.score ?? 0);
    text.ParseInt64Result zero = text.tryParseInt64("0");
    text.ParseInt64Result bad = text.tryParseInt64("oops");
    text.ParseInt8Result high = text.tryParseInt8("128");
    text.ParseUInt8Result low = text.tryParseUInt8("-1");
    text.ParseInt8Result limit = text.tryParseInt8("-128");
    print(zero.success && zero.value == 0 && !bad.success &&
          !high.success && !low.success && limit.success && limit.value == -128);
    try { "128".parseInt8(); throw UnexpectedSuccess(); }
    catch (ConversionError errorValue) { print("caught"); }
}
"""
BAD = [
    ("", "constructor must initialize"),
    ("constructor() { this.report = null; }", "cannot be cleared"),
    ("constructor(bool b) { if (b) { this.report = new Report(); } }", "must initialize"),
    ("constructor(bool b) { if (b) { return; } this.report = new Report(); }",
     "returns before initializing"),
    ("constructor() { weak Report r = &this.report; this.report = new Report(); }",
     "read before initialization"),
    ("constructor() { this.report = new Report(); } void clear() { this?.report = null; }",
     "cannot be cleared"),
]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    compiler = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        invoke(root, compiler, "create", "cli", "children")
        app = root / "children"
        src = app / "src/children/main.meo"
        expected = "7\ntrue\n7\ntrue\ncaught"
        published = PublishedProject.publish(app, compiler, src, PROGRAM, expected)
        for body, message in BAD:
            code = HEADER + "class Student { embed Report report; " + body + " }\nvoid main() {}\n"
            src.write_text(code, encoding="utf8")
            published.reject(body, message)
        for declaration, reason in [
            ("class Loop { embed Loop next = new Loop(); }", "embedded ownership cycle"),
            ("bool test(weak Report r) { return r?.score == 0; }", "expected non-null"),
            ("string describe(weak Report r) { return `${r?.score}`; }", "expected non-null"),
            ("void show(weak Report r) { print(r?.score); }", "resolve guarded value"),
            ('int64 missing() { try { "128".parseInt8(); return 1; } catch (ConversionError e) {} }',
             "must return int64"),
            ("int64? read() { return null; }", "nullable value types"),
            ("class Box { string? name; }", "nullable value types"),
            ("void read(weak List<bool?> values) {}", "nullable value types"),
            ("void read() { float64? number = null; }", "nullable value types"),
        ]:
            src.write_text(HEADER + declaration + "\nvoid main() {}\n", encoding="utf8")
            published.reject(declaration, reason)
        published.verify(expected)
        src.write_text(PROGRAM, encoding="utf8")
        assert invoke(app, compiler, "run").stdout.strip() == expected
    print("PASS initialized embedded children, replacement, weak expiry and rollback")


if __name__ == "__main__":
    main()
