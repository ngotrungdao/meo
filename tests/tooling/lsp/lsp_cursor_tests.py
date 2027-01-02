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
record Ticket { int64 idValue; }
class Point { int64 xValue; constructor(int64 xValue) { this.xValue = xValue; } }
class Line { weak Point pointView; constructor(weak Point pointView) { this.pointView = pointView; } }
class Holder<T : value> {
    T itemValue;
    constructor(T xValue) { this.itemValue = xValue; }
}
class Box {
    int64 yValue;
    int64 _secret() { return 1; }
    int64 read() { return 0; }
}
T identity<T : value>(T aValue) { return aValue; }
int64 add(int64 leftValue) { return leftValue; }
int64 add(int64 leftValue, {int64 rightValue, int64 more}) {
    return leftValue + rightValue + more;
}
void main() {
    own Holder<int64> holder = new Holder<int64>(1);
    own Box boxOwner = new Box();
    weak Box boxView = &boxOwner;
    weak Point expired = null;
    own Channel<Ticket> queue = new Channel<Ticket>(1, 64);
    Ticket ticketValue = Ticket(2);
    own Point pointOwner = new Point(2);
    weak Point argument = &pointOwner;
    own Line line = new Line(argument);
    string tổng = "😀";
    """
VALID = PREFIX + 'print(add(identity<int64>(1), more = 3, rightValue = pointOwner.xValue));\n}\n'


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

    channel = PREFIX + ("own Channel<int64> ch = new Channel<int64>(1, 128); "
                        "Receiver<int64> rx = ch.receiver(); ")
    _, errors = query("print(rx.tryReceive().val|ue)", prefix=channel)
    assert errors and "before reading value" in errors[0]["message"], errors
    bound = channel + "ReceiveResult<int64> result = rx.tryReceive(); "
    items, errors = query("print(result.|status == ChannelStatus.Received)", prefix=bound)
    assert "status" in items and "value" not in items and not errors, (items, errors)
    items, errors = query("print(result.|value)", suffix="; } }",
                          prefix=bound + "if (result.status == ChannelStatus.Received) { ")
    assert "value" in items and not errors, (items, errors)
    sets = PREFIX + "own List<embed Set<int64>> sets = new List<embed Set<int64>>(); "
    _, errors = query("int64 count = sets[0]?.cou|nt() ?? 0", prefix=sets)
    assert not errors, errors

    invalid = PREFIX.replace("class Point", "struct Point")
    _, errors = query("pointOwner.x|Value", prefix=invalid)
    assert errors and "ordinary structs have been removed" in errors[0]["message"], errors
    assert errors[0]["range"]["start"] == position(invalid, "struct Point"), errors
    assert set(complete("ticketValue.|")) == {"idValue"}
    assert set(complete("line.pointView?.|")) == {"xValue"}
    assert set(complete("boxView?.|")) == {"read", "yValue"}
    assert set(complete("boxOwner.|")) == {"read", "yValue"}
    assert not complete("boxView.|") and not complete("boxOwner?.|")
    assert not complete("expired.|")
    access = '''module cursor_demo;
import std.console {print};
class Base {
    protected int64 guardedValue;
    protected int64 secret(){return 1;}
    int64 open(){return 2;}
}
class Derived extends Base {
    void probe(weak Base baseView, weak Derived derived){
'''
    access_end = '; }} void main(){}'
    base_items = complete('baseView?.|', prefix=access, suffix=access_end)
    assert set(base_items) == {'open'}, base_items
    derived_items = complete('derived?.|', prefix=access, suffix=access_end)
    assert {'open', 'secret', 'guardedValue', 'probe'} <= set(derived_items), derived_items
    super_items = complete('super?.|', prefix=access, suffix=access_end)
    assert set(super_items) == {'open', 'secret'}, super_items
    refined = complete('if(baseView is Derived){baseView?.|;}', prefix=access,
                       suffix='}} void main(){}')
    assert {'secret', 'guardedValue'} <= set(refined), refined
    constructor = ('module cursor_demo;class ConstructorBox {int64 nValue;'
                   'int64 read(){return 0;}constructor(){')
    assert set(complete('this.|', prefix=constructor, suffix=';}} void main(){}')) == {'nValue'}
    abstract = ('module cursor_demo;abstract class Parent {'
                'protected abstract int64 deferred();int64 open(){return 2;}}'
                'class Child extends Parent {protected override int64 deferred(){return 1;}void probe(){')
    assert set(complete('super?.|', prefix=abstract, suffix=';}}void main(){}')) == {'open'}
    assert not (query('baseView?.secret(|)', True, prefix=access, suffix=access_end) or {}).get('signatures')
    assert (query('derived?.secret(|)', True, prefix=access, suffix=access_end) or {}).get('signatures')
    original = source.read_bytes()
    binary = root / 'build' / ('cursor_demo.exe' if exe.suffix == '.exe' else 'cursor_demo')
    preserved = binary.read_bytes()
    try:
        for invalid in ('baseView?.secret()', 'baseView?.guardedValue'):
            source.write_text(access + 'int64 nValue=' + invalid + ' ?? 0' + access_end, encoding='utf8')
            failed = invoke(root, exe, 'check', status=1)
            assert "requires a receiver of class 'Derived'" in failed.stderr, failed
            assert binary.read_bytes() == preserved
        for expression in ('derived?.secret()', 'super?.secret()'):
            source.write_text(access + 'print(' + expression + ' ?? -1); }} '
                              'void main(){own Derived dOwner=new Derived();weak Base bView=&dOwner;'
                              'weak Derived d=&dOwner;dOwner.probe(bView,d);}', encoding='utf8')
            assert invoke(root, exe, 'run').stdout.strip() == '1'
    finally:
        source.write_bytes(original)
    assert complete("holder.it|")["itemValue"]["detail"] == "int64"
    assert "count" in complete("tổng.trim().co|")
    assert "count" in complete("tổng.co|")
    assert "count" in complete('"hello".cou|')
    assert "print" in complete("pr|")
    assert "Point" in complete("Poi|")
    assert "Ticket" in complete("Tic|")
    assert "struct" not in complete("str|", prefix="module cursor_demo;\n", suffix="")
    assert set(complete("lib.|")) == {"answer"}
    assert "helpers" in complete("import hel|", prefix="module cursor_demo;\n")
    assert "std.console" in complete("import std.co|", prefix="module cursor_demo;\n")
    assert "print" in complete("import std.console { pr|", prefix="module cursor_demo;\n", suffix="")
    assert not complete("// la|") and not complete('"la|"')
    assert "laterValue" not in complete("la|", suffix="; int64 laterValue = 2; }")
    assert "pointOwner" not in complete("poi|", prefix=PREFIX.replace("pointOwner", "renamedOwner"))
    assert "pointOwner" in complete("poi|", suffix="; bad syntax ...")
    text = 'print("😀"); t|ổng'
    item = complete(text)["tổng"]
    expected = PREFIX + text.replace("|", "") + ";"
    start = position(expected, "tổng;", 0)
    assert item["textEdit"] == {"range": {"start": start,
        "end": position(expected, "tổng;", len("tổng"))}, "newText": "tổng"}, item
    assert len(help_at("add(|")["signatures"]) == 2
    assert len(help_at("add(|1)")["signatures"]) == 1
    assert help_at("add(identity(1), more = |")["activeParameter"] == 2
    assert help_at("add(1, more = 3, |")["activeParameter"] == 1
    assert help_at("add(1, more = identity<int64>(|")["signatures"][0]["label"] == "int64 identity(int64 aValue)"
    assert not help_at("add(1, missingValue = |")
    assert not help_at("add(1, more = 1, more = |")
    assert not help_at("identity<int64, bool>(|")
    assert help_at("new Holder<int64>(|")["signatures"][0]["parameters"][0]["label"] == "int64 xValue"
    assert help_at("Ticket(|")["signatures"][0]["parameters"][0]["label"] == "int64 idValue"
    assert help_at("new Point(|")["signatures"][0]["parameters"][0]["label"] == "int64 xValue"
    assert help_at("tổng.count(|")["signatures"][0]["label"] == "int64 count(string)"
    assert not help_at("pointOwner.read(|")
    assert help_at("boxOwner.read(|")["signatures"][0]["label"] == "int64 read()"
    assert help_at("lib.answer(|")["signatures"][0]["label"] == "int64 answer()"

    # An editor probe may suggest a repair, but never accept the original typo.
    items, diagnostics = query("int64 resultValue = boxOwner.rea|()")
    bad = PREFIX + "int64 resultValue = boxOwner.rea(); }"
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
