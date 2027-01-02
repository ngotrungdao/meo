"""Phase 46 real-project checks for observation, expiry and primitive presence."""
import argparse
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[3]
if not __package__:
    sys.path.append(str(ROOT))

from tests.support.project import evidence_directory, invoke
from tests.support.allocations import audit_allocations
from tests.interop.providers.native_analysis_tests import _edit, _update, _server, position, test_uri


def primitives():
    types = {f"{prefix}int{width}": "0" for prefix in ("", "u") for width in (8, 16, 32, 64)}
    types.update(bool="false", char4="(0).toChar4()", float32="0.0", float64="0.0", string='""')
    fields = []
    body = []
    for t, v in types.items():
        fields.append(f"{t} a{t} = {v};")
        body.append(f"""
    {t} got{t} = container.child?.a{t} ?? throw Missing();
    own List<{t}> list{t} = new List<{t}>();
    list{t}.add({v});
    weak List<{t}> view{t} = &list{t};
    {t} first{t} = view{t}?.[0] ?? throw Missing();
    own Map<int64, {t}> map{t} = new Map<int64, {t}>();
    map{t}[0] = {v};
    {t} hit{t} = map{t}[0] ?? throw Missing();
    bool missed{t} = false;
    try {{ {t} absent{t} = map{t}[1] ?? throw Missing(); }}
    catch (Missing failure{t}) {{ missed{t} = true; }}
    print(missed{t} && got{t} == first{t} && first{t} == hit{t});
""")
    return """module access;
import std.console { print };
exception Missing {}
class Child { """ + "\n".join(fields) + """ }
class Container { embed Child child = new Child(); }
void main() {
    own Container container = new Container();
    weak Child old = &container.child;
""" + "".join(body) + "    container.child = new Child();\n" + "".join(
        f"    try {{ {t} invalid{t} = old?.a{t} ?? throw Missing(); print(false); }}"
        f" catch (Missing expected{t}) {{ print(true); }}\n" for t in types) + "}\n"


SCHOOL = """school.classes = new List<embed Person>();
    school.classes?.add(new Person());
    school.classes?.[0]?.students = new List<embed Student>();
    school.classes?.[0]?.students?.add(new Student());
    school.classes?.[0]?.students?.add(new Student());
    school.classes?.[0]?.students?.add(new Student());
    weak Report saved = school.classes?.[0]?.students?.[2]?.report;
    int64 grade = school.classes?.[0]?.students?.[2]?.report?.physicGrade ?? -1;
    print(grade);
    saved?.physicGrade = 0;
    print(school.classes?.[0]?.students?.[2]?.report?.physicGrade ?? -1);
    school.classes?.[0]?.students?.[2]?.report = new Report();
    print(saved == null);
    print(school.classes?.[0]?.students?.[2]?.report?.physicGrade ?? -1);
    own List<embed Student> items = new List<embed Student>();
    items.add(new Student());
    show(&items[0]);
    own Map<int64, embed Student> byId = new Map<int64, embed Student>();
    show(&byId[1]);
"""


def editor(compiler, app, src, text):
    uri = test_uri(src)
    with _server(compiler, app, None) as client:
        _edit(client, uri, 1, text)
        for token, expected in (("report;\n    int64 grade", "weak Report report"),
                                ("students?.[2]?.report;", "weak List<embed Student> students"),
                                ("physicGrade ?? -1;\n    print(grade", "guarded int64 physicGrade")):
            hover = client.request("textDocument/hover", {
                "textDocument": {"uri": uri}, "position": position(text, token)})
            assert expected in hover["result"]["contents"]["value"], hover
        for version, (old, new, error) in enumerate((
                ("show(&items[0])", "show(items[0])", "embedded"),
                ("saved = school", "saved = &school", "'&' requires")), 2):
            diagnostics = _update(client, uri, version, text.replace(old, new))
            assert diagnostics and error in diagnostics[0]["message"], diagnostics
        _edit(client, uri, 4, text)


def run(root, compiler):
    invoke(root, compiler, "create", "cli", "access")
    app = root / "access"
    src = app / "src/access/main.meo"
    fixture = Path(__file__).with_name("access_cases.json")
    groups = json.loads(fixture.read_text(encoding="utf8"))["fixtures"]
    for group in groups:
        for row in group["cases"]:
            def write(body):
                src.write_text(group["prefix"] + "    " + body + group["suffix"], encoding="utf8")
            write(row["body"])
            check = invoke(app, compiler, "check", status=0 if row["accepted"] else 1)
            if not row["accepted"]:
                line = group["prefix"].count("\n") + 1
                assert f"main.meo:{line}:" in check.stderr, (row, check)
                if row["id"] in (7, 9, 12, 13, 28, 30, 31, 38, 39, 41):
                    assert "'&' requires" in check.stderr, (row, check)
                if row["id"] in (4, 17, 23):
                    assert "embedded" in check.stderr, (row, check)
            if "repair" in row:
                write(row["repair"])
                invoke(app, compiler, "check")
            if "stdout" in row or "runtime_error" in row:
                invoke(app, compiler, "build")
                proc = invoke(app, compiler, "run", status=int("runtime_error" in row))
                if "runtime_error" in row:
                    assert row["runtime_error"] in proc.stderr, (row, proc)
                else:
                    assert proc.stdout.strip() == row["stdout"], (row, proc)
    school = groups[-1]["prefix"] + "    " + SCHOOL + groups[-1]["suffix"]
    for text, expected in ((primitives(), ["true"] * 26),
                           (school, ["42", "0", "true", "42", "42", "-1"])):
        src.write_text(text, encoding="utf8")
        invoke(app, compiler, "check")
        invoke(app, compiler, "build")
        actual = invoke(app, compiler, "run").stdout.split()
        assert actual == expected, actual
    editor(compiler, app, src, school)
    raw = root / "school.meo"
    raw.write_text(school.split("\n", 1)[1], encoding="utf8")
    audit_allocations(root, compiler, raw, "42\n0\ntrue\n42\n42\n-1")
    print("PASS guarded access and direct element projection")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    with evidence_directory("meo-access-") as directory:
        run(directory, parser.parse_args().compiler.resolve(strict=True))

