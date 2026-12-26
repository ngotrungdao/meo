#!/usr/bin/env python3
"""Cursor queries on a real project with unsaved, incomplete statements."""

import argparse
from pathlib import Path
import subprocess
import tempfile

from lsp_client import LspClient
from lsp_feature_tests import position, test_uri

PREFIX = """module cursor_demo;
import std.console { print };
import helpers as lib;
struct Point { int64 v_x; int64 read() { return 2; } }
struct Line { Point v_point; }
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
    Point v_point = Point(2);
    Line v_line = Line(v_point);
    string v_tổng = "😀";
    """
VALID = PREFIX + 'print(add(identity<int64>(1), v_more = 3, v_right = v_point.read()));\n}\n'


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

    assert set(complete("v_line.v_point.|")) == {"read", "v_x"}
    assert set(complete("w_box?.|")) == {"read", "v_y"}
    assert set(complete("s_box.|")) == {"read", "v_y"}
    assert not complete("w_box.|") and not complete("s_box?.|")
    assert not complete("v_optional.|")
    assert complete("s_holder.v_|")["v_item"]["detail"] == "int64"
    assert "count" in complete("v_tổng.trim().co|")
    assert "count" in complete("v_tổng.co|")
    assert "count" in complete('"hello".cou|')
    assert "print" in complete("pr|")
    assert "Point" in complete("Poi|")
    assert set(complete("lib.|")) == {"answer"}
    assert "helpers" in complete("import hel|", prefix="module cursor_demo;\n")
    assert "std.console" in complete("import std.co|", prefix="module cursor_demo;\n")
    assert "print" in complete("import std.console { pr|", prefix="module cursor_demo;\n", suffix="")
    assert not complete("// v_|") and not complete('"v_|"')
    assert "v_later" not in complete("v_|", suffix="; int64 v_later = 2; }")
    assert "v_point" not in complete("v_p|", prefix=PREFIX.replace("v_point", "v_renamed"))
    assert "v_point" in complete("v_p|", suffix="; bad syntax ...")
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
    assert help_at("Point(|")["signatures"][0]["parameters"][0]["label"] == "int64 v_x"
    assert help_at("v_tổng.count(|")["signatures"][0]["label"] == "int64 count(string)"
    assert help_at("v_point.read(|")["signatures"][0]["label"] == "int64 read()"
    assert help_at("lib.answer(|")["signatures"][0]["label"] == "int64 answer()"

    # An editor probe may suggest a repair, but never accept the original typo.
    items, diagnostics = query("int64 v_result = v_point.rea|()")
    bad = PREFIX + "int64 v_result = v_point.rea(); }"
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
