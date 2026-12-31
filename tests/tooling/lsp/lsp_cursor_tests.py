#!/usr/bin/env python3
"""Cursor queries on a real project with unsaved, incomplete statements."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import subprocess
import tempfile

from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.lsp.lsp_feature_tests import position, test_uri
from tests.support.project import invoke

PREFIX = """module cursor_demo;
import std.console { print };
import helpers as lib;
record Ticket { int64 v_id; }
class Point { int64 v_x; constructor(int64 v_x) { this.v_x = v_x; } }
class Line { Point w_point; constructor(Point w_point) { this.w_point = w_point; } }
class Holder<T : value> {
    T v_item;
    constructor(T v_x) { this.v_item = v_x; }
}
class Box {
    int64 v_y;
    int64 _secret() { return 1; }
    int64 read() { return 0; }
}
T identity<T : value>(T v_a) { return v_a; }
int64 add(int64 v_left) { return v_left; }
int64 add(int64 v_left, {int64 v_right, int64 v_more}) {
    return v_left + v_right + v_more;
}
void main() {
    Holder<int64> s_holder = new Holder<int64>(1);
    Box s_box = new Box();
    Box w_box = s_box;
    string? v_optional = null;
    Channel<Ticket> s_queue = new Channel<Ticket>(1, 64);
    Ticket v_ticket = Ticket(2);
    Point s_point = new Point(2);
    Point w_argument = s_point;
    Line s_line = new Line(w_argument);
    string v_tổng = "😀";
    """
VALID = PREFIX + 'print(add(identity<int64>(1), v_more = 3, v_right = s_point.v_x));\n}\n'


def exercise(client, root, source, exe):
    uri = test_uri(source)
    version = 0
    init = client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
    caps = init["result"]["capabilities"]
    assert "." in caps["completionProvider"]["triggerCharacters"]
    assert "," in caps["signatureHelpProvider"]["triggerCharacters"]
    client.send_notification("initialized", {})

    def query(fragment, signature=False, prefix=PREFIX, suffix="; }"):
        nonlocal version
        version += 1
        marked = prefix + fragment + suffix
        at = position(marked, "|")
        text = marked.replace("|", "")
        doc = dict(uri=uri, version=version)
        if version == 1:
            client.send_notification("textDocument/didOpen", {
                "textDocument": dict(doc, languageId="meo", text=text)})
        else:
            client.send_notification("textDocument/didChange", {
                "textDocument": doc, "contentChanges": [{"text": text}]})
        errors = client.notification("textDocument/publishDiagnostics",
            lambda msg: msg["params"]["uri"] == uri and msg["params"]["version"] == version)
        method = "signatureHelp" if signature else "completion"
        result = client.request("textDocument/" + method, {
            "textDocument": {"uri": uri}, "position": at})["result"]
        if signature:
            return result
        return {item["label"]: item for item in result["items"]}, errors["params"]["diagnostics"]

    def complete(*args, **kwargs):
        return query(*args, **kwargs)[0]

    def help_at(fragment):
        return query(fragment, True)

    invalid = PREFIX.replace("class Point", "struct Point")
    _, errors = query("s_point.v_|x", prefix=invalid)
    assert errors and "ordinary structs have been removed" in errors[0]["message"], errors
    assert errors[0]["range"]["start"] == position(invalid, "struct Point"), errors
    assert set(complete("v_ticket.|")) == {"v_id"}
    assert set(complete("s_line.w_point?.|")) == {"v_x"}
    assert set(complete("w_box?.|")) == {"read", "v_y"}
    assert set(complete("s_box.|")) == {"read", "v_y"}
    assert not complete("w_box.|") and not complete("s_box?.|")
    assert not complete("v_optional.|")
    access = '''module cursor_demo;
import std.console {print};
class Base {
    protected int64 v_guarded;
    protected int64 secret(){return 1;}
    int64 open(){return 2;}
}
class Derived extends Base {
    void probe(Base w_base, Derived w_derived){
'''
    access_end = '; }} void main(){}'
    base_items = complete('w_base?.|', prefix=access, suffix=access_end)
    assert set(base_items) == {'open'}, base_items
    derived_items = complete('w_derived?.|', prefix=access, suffix=access_end)
    assert {'open', 'secret', 'v_guarded', 'probe'} <= set(derived_items), derived_items
    super_items = complete('super?.|', prefix=access, suffix=access_end)
    assert set(super_items) == {'open', 'secret'}, super_items
    refined = complete('if(w_base is Derived){w_base?.|;}', prefix=access,
                       suffix='}} void main(){}')
    assert {'secret', 'v_guarded'} <= set(refined), refined
    constructor = ('module cursor_demo;class ConstructorBox {int64 v_n;'
                   'int64 read(){return 0;}constructor(){')
    assert set(complete('this.|', prefix=constructor, suffix=';}} void main(){}')) == {'v_n'}
    abstract = ('module cursor_demo;abstract class Parent {'
                'protected abstract int64 deferred();int64 open(){return 2;}}'
                'class Child extends Parent {protected override int64 deferred(){return 1;}void probe(){')
    assert set(complete('super?.|', prefix=abstract, suffix=';}}void main(){}')) == {'open'}
    assert not (query('w_base?.secret(|)', True, prefix=access, suffix=access_end) or {}).get('signatures')
    assert (query('w_derived?.secret(|)', True, prefix=access, suffix=access_end) or {}).get('signatures')
    original = source.read_bytes()
    binary = root / 'build' / ('cursor_demo.exe' if exe.suffix == '.exe' else 'cursor_demo')
    preserved = binary.read_bytes()
    try:
        for invalid in ('w_base?.secret()', 'w_base?.v_guarded'):
            source.write_text(access + 'int64 v_n=' + invalid + ' ?? 0' + access_end, encoding='utf8')
            failed = invoke(root, exe, 'check', status=1)
            assert "requires a receiver of class 'Derived'" in failed.stderr, failed
            assert binary.read_bytes() == preserved
        for expression in ('w_derived?.secret()', 'super?.secret()'):
            source.write_text(access + 'print(' + expression + ' ?? -1); }} '
                              'void main(){Derived s_d=new Derived();Base w_b=s_d;'
                              'Derived w_d=s_d;s_d.probe(w_b,w_d);}', encoding='utf8')
            assert invoke(root, exe, 'run').stdout.strip() == '1'
    finally:
        source.write_bytes(original)
    assert complete("s_holder.v_|")["v_item"]["detail"] == "int64"
    assert "count" in complete("v_tổng.trim().co|")
    assert "count" in complete("v_tổng.co|")
    assert "count" in complete('"hello".cou|')
    assert "print" in complete("pr|")
    assert "Point" in complete("Poi|")
    assert "Ticket" in complete("Tic|")
    assert "struct" not in complete("str|", prefix="module cursor_demo;\n", suffix="")
    assert set(complete("lib.|")) == {"answer"}
    assert "helpers" in complete("import hel|", prefix="module cursor_demo;\n")
    assert "std.console" in complete("import std.co|", prefix="module cursor_demo;\n")
    assert "print" in complete("import std.console { pr|", prefix="module cursor_demo;\n", suffix="")
    assert not complete("// v_|") and not complete('"v_|"')
    assert "v_later" not in complete("v_|", suffix="; int64 v_later = 2; }")
    assert "s_point" not in complete("s_p|", prefix=PREFIX.replace("s_point", "s_renamed"))
    assert "s_point" in complete("s_p|", suffix="; bad syntax ...")
    text = 'print("😀"); v_t|ổng'
    item = complete(text)["v_tổng"]
    expected = PREFIX + text.replace("|", "") + ";"
    start = position(expected, "v_tổng;", 0)
    assert item["textEdit"] == {"range": {"start": start,
        "end": position(expected, "v_tổng;", len("v_tổng"))}, "newText": "v_tổng"}, item
    assert len(help_at("add(|")["signatures"]) == 2
    assert len(help_at("add(|1)")["signatures"]) == 1
    assert help_at("add(identity(1), v_more = |")["activeParameter"] == 2
    assert help_at("add(1, v_more = 3, |")["activeParameter"] == 1
    assert help_at("add(1, v_more = identity<int64>(|")["signatures"][0]["label"] == "int64 identity(int64 v_a)"
    assert not help_at("add(1, v_missing = |")
    assert not help_at("add(1, v_more = 1, v_more = |")
    assert not help_at("identity<int64, bool>(|")
    assert help_at("new Holder<int64>(|")["signatures"][0]["parameters"][0]["label"] == "int64 v_x"
    assert help_at("Ticket(|")["signatures"][0]["parameters"][0]["label"] == "int64 v_id"
    assert help_at("new Point(|")["signatures"][0]["parameters"][0]["label"] == "int64 v_x"
    assert help_at("v_tổng.count(|")["signatures"][0]["label"] == "int64 count(string)"
    assert not help_at("s_point.read(|")
    assert help_at("s_box.read(|")["signatures"][0]["label"] == "int64 read()"
    assert help_at("lib.answer(|")["signatures"][0]["label"] == "int64 answer()"

    # An editor probe may suggest a repair, but never accept the original typo.
    items, diagnostics = query("int64 v_result = s_box.rea|()")
    bad = PREFIX + "int64 v_result = s_box.rea(); }"
    assert "read" in items and diagnostics, (items, diagnostics)
    assert diagnostics[0]["range"]["start"] == position(bad, "rea();"), diagnostics
    binary = root / "build" / ("cursor_demo.exe" if exe.suffix == ".exe" else "cursor_demo")
    prior = binary.read_bytes()
    source.write_bytes(bad.encode())
    failed = subprocess.run([exe, "build"], cwd=root, capture_output=True)
    assert failed.returncode and binary.read_bytes() == prior
    assert diagnostics[0]["message"].encode() in failed.stderr, failed.stderr
    assert f"main.meo:{diagnostics[0]['range']['start']['line'] + 1}:".encode() in failed.stderr
    source.write_bytes(bad.replace("rea();", "read();").encode())
    subprocess.run([exe, "build"], cwd=root, check=True)
    client.request("shutdown")
    client.send_notification("exit")
    assert client.wait_exit() == 0, client.stderr


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    exe = parser.parse_args().compiler.resolve()
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([exe, "create", "cli", "cursor_demo"], cwd=work, check=True)
        root = Path(work) / "cursor_demo"
        source = root / "src/cursor_demo/main.meo"
        source.write_bytes(VALID.encode())
        helper = root / "src/helpers/lib.meo"
        helper.parent.mkdir()
        helper.write_text("module helpers; public int64 answer() { return 1; } "
                          "int64 hidden() { return 2; }", encoding="utf8")
        subprocess.run([exe, "build"], cwd=root, check=True)
        client = LspClient([exe, "lsp", "--stdio"], cwd=root)
        try:
            exercise(client, root, source, exe)
        finally:
            client.close()
    print("PASS compiler-backed completion and signature help")


if __name__ == "__main__":
    main()
