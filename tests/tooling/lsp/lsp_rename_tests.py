#!/usr/bin/env python3
"""Project rename transactions over open overrides and closed sources."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
import subprocess
import tempfile

from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.lsp.lsp_feature_tests import position, test_uri
from tests.interop.providers.native_analysis_tests import _edit, _server

MAIN = """module rename_demo;
import helpers as lib;
import helpers as second;
import helpers;
import std.console as io;
import std.console { print };
T deferred<T : value>(T argValue) {
    own lib.Point temp = new lib.Point(1);
    weak lib.Point tempView = &temp;
    string descValue = `lib literal ${lib.amount(tempView)}`;
    return argValue;
}
void main() {
    outer: while (true) {
        inner: while (true) {
            if (false) { continue outer; }
            break outer;
        }
    }
    outer: while (false) { break outer; }
    string nameValue = "break outer;";
    // continue outer;
    int64 đếm = lib.add(deltaValue = 2);
    int64 secondValue = other();
    print(đếm + secondValue);
    own lib.Point pointOwner = new lib.Point(3);
    weak lib.Point pointView = &pointOwner;
    int64 resultValue = second.amount(pointView);
    string descValue = `lib literal ${lib.amount(pointView)}`;
    // lib.add and đếm stay in this comment
    io.print("lib.add đếm");
}
"""
HELPER = """module helpers;
public class Point { int64 xValue; constructor(int64 nValue) { this.xValue = nValue; } }
public int64 amount(weak Point pView) { return pView?.xValue ?? 0; }
public int64 add({int64 deltaValue}) { return deltaValue + 1; }
int64 taken(int64 xValue) { return xValue; }
"""
OTHER = """module rename_demo;
import helpers { add };
import helpers as lib;
int64 same(weak lib.Point pView) { return lib.amount(pView); }
int64 other() { return add(deltaValue = 4); }
"""
UNRELATED = """module unrelated;
int64 add() { return 55; }
"""


def test_project(exe, root):
    files = {
        "main": root / "src/rename_demo/main.meo",
        "helper": root / "src/helpers/lib.meo",
        "other": root / "src/rename_demo/other.meo",
        "unrelated": root / "src/unrelated/lib.meo",
    }
    sources = dict(main=MAIN, helper=HELPER, other=OTHER, unrelated=UNRELATED)
    for key, path in files.items():
        path.parent.mkdir(exist_ok=True)
        path.write_bytes(sources[key].encode())
    subprocess.run([exe, "build"], cwd=root, check=True)
    client = LspClient([exe, "lsp", "--stdio"], cwd=root)
    uri = {key: test_uri(path) for key, path in files.items()}
    versions = {}

    def update(key, text):
        sources[key] = text
        versions[key] = versions.get(key, 0) + 1
        doc = dict(uri=uri[key], version=versions[key])
        if versions[key] == 1:
            client.send_notification("textDocument/didOpen", {
                "textDocument": dict(doc, languageId="meo", text=text)})
        else:
            client.send_notification("textDocument/didChange", {
                "textDocument": doc, "contentChanges": [{"text": text}]})
        return client.notification("textDocument/publishDiagnostics",
            lambda m: m["params"]["uri"] == uri[key] and
            m["params"]["version"] == versions[key])["params"]["diagnostics"]

    def rename(key, needle, new=None, rejected=False):
        params = {"textDocument": {"uri": uri[key]}, "position": position(sources[key], needle)}
        if new is not None:
            params["newName"] = new
        response = client.request("textDocument/" + ("rename" if new is not None else "prepareRename"), params)
        if rejected:
            assert response.get("error", {}).get("message") and "result" not in response, response
            return response["error"]
        assert "result" in response, response
        return response["result"]

    def preview(changes, old, new):
        result = {}
        for change in changes["documentChanges"]:
            doc = change["textDocument"]
            key = next(k for k, path in files.items() if doc["uri"].endswith("/" + path.parent.name + "/" + path.name))
            assert key not in result and doc["version"] == versions.get(key)
            data = sources[key].encode("utf-16-le")
            lines = sources[key].splitlines(keepends=True)

            def byte(pos):
                return len("".join(lines[:pos["line"]]).encode("utf-16-le")) + pos["character"] * 2

            last = len(data)
            for edit in reversed(change["edits"]):
                start, end = map(byte, (edit["range"]["start"], edit["range"]["end"]))
                assert end <= last and data[start:end].decode("utf-16-le") == old
                assert edit["newText"] == new
                data = data[:start] + new.encode("utf-16-le") + data[end:]
                last = start
            result[key] = data.decode("utf-16-le")
        return result

    try:
        caps = client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
        assert caps["result"]["capabilities"]["renameProvider"]["prepareProvider"]
        client.send_notification("initialized", {})
        assert not update("main", MAIN.replace("void main", "// unsaved 😀\nvoid main"))
        assert not update("helper", HELPER)
        label_text = sources["main"]
        assert rename("main", "outer;")["placeholder"] == "outer"
        label = preview(rename("main", "outer;", "vòng"), "outer", "vòng")
        assert label == {"main": label_text.replace("outer", "vòng", 3)}, label
        assert preview(rename("main", "outer:", "vòng"), "outer", "vòng") == label
        assert preview(rename("main", "outer:", "nameValue"), "outer", "nameValue") == {
            "main": label_text.replace("outer", "nameValue", 3)}
        for invalid in ("inner", "while", "bad name", "٣bad"):
            rename("main", "outer:", invalid, rejected=True)
        doc = {"uri": uri["main"]}
        refs = client.request("textDocument/references", {
            "textDocument": doc, "position": position(label_text, "outer:"),
            "context": {"includeDeclaration": True}})["result"]
        assert [ref["range"]["start"] for ref in refs] == [
            position(label_text, "outer:"), position(label_text, "continue outer", 9),
            position(label_text, "break outer", 6)], refs
        target = client.request("textDocument/definition", {
            "textDocument": doc, "position": position(label_text, "outer;")})["result"]
        assert target == refs[0], target
        marks = client.request("textDocument/documentHighlight", {
            "textDocument": doc, "position": position(label_text, "outer:")})["result"]
        assert [m["range"] for m in marks] == [r["range"] for r in refs], marks
        assert not client.request("workspace/symbol", {"query": "outer"})["result"]
        invalid_text = label_text.replace("continue outer;", "continue lost;")
        errors = update("main", invalid_text)
        assert any("no enclosing loop" in e["message"] and
                   e["range"]["start"] == position(invalid_text, "lost;") for e in errors), errors
        assert not update("main", label_text)
        assert rename("main", "lib.add")["placeholder"] == "lib"
        alias = preview(rename("main", "lib.add", "toán"), "lib", "toán")
        assert alias == {"main": sources["main"].replace("as lib;", "as toán;")
                         .replace("lib.add", "toán.add", 1).replace("lib.Point", "toán.Point")
                         .replace("lib.amount", "toán.amount")}, alias
        assert rename("main", "lib;")["placeholder"] == "lib"
        assert preview(rename("main", "lib;", "toán"), "lib", "toán") == alias
        std = preview(rename("main", "io.print", "output"), "io", "output")
        assert std == {"main": sources["main"].replace("as io;", "as output;")
                       .replace("io.print", "output.print")}, std
        for invalid in ["helpers", "second", "print", "class", "٣invalid", "bad name"]:
            rename("main", "lib;", invalid, rejected=True)
        rename("main", "helpers as", rejected=True)
        rename("main", "helpers;", rejected=True)
        assert rename("main", "add(")["placeholder"] == "add"
        edited = preview(rename("main", "add(", "cộng"), "add", "cộng")
        assert edited == {"main": sources["main"].replace("lib.add", "lib.cộng", 1),
                          "helper": HELPER.replace("add", "cộng"),
                          "other": OTHER.replace("add", "cộng")}, edited
        local = preview(rename("main", "đếm", "countValue"), "đếm", "countValue")
        assert local == {"main": sources["main"].replace("đếm", "countValue", 2)}
        named = preview(rename("helper", "deltaValue", "stepValue"), "deltaValue", "stepValue")
        assert named == {key: sources[key].replace("deltaValue", "stepValue") for key in edited}, named
        for name in ["if", "final", "try", "own", "alias", "٣abc", "has space", "_add", "taken", ""]:
            rename("main", "add(", name, rejected=True)
        for name in ["count", "countOwner", "value", "object", "★count"]:
            assert preview(rename("main", "đếm", name), "đếm", name) == {
                "main": sources["main"].replace("đếm", name, 2)}
        for name in ["_count", "secondValue"]:
            rename("main", "đếm", name, rejected=True)
        for token in ["print(", "main()", "add and", "add đếm"]:
            rename("main", token, rejected=True)
        assert not update("helper", HELPER + "public int64 add() { return 4; }\n")
        assert "ambiguous" in rename("main", "add(", rejected=True)["message"]
        assert not update("helper", HELPER)
        rename("main", "add(")
        assert not update("main", sources["main"] + "// revision\n")
        assert rename("main", "add(", "sum", True)["code"] == -32801
        files["other"].write_bytes(("// changed externally\n" + OTHER).encode())
        assert rename("main", "add(", "sum", True)["code"] == -32801
        files["other"].write_bytes(OTHER.encode())
        assert update("main", MAIN + "broken")
        rename("helper", "add(", rejected=True)
        assert not update("main", MAIN)
        assert all(path.read_bytes() == sources[key].encode() for key, path in files.items())
        edited = preview(rename("helper", "add(", "cộng"), "add", "cộng")
        alias = preview(rename("main", "lib;", "toán"), "lib", "toán")
        client.request("shutdown")
        client.send_notification("exit")
        assert client.wait_exit() == 0, client.stderr
    finally:
        client.close()

    for state in (label, alias, edited, sources):
        for key, text in state.items():
            files[key].write_bytes(text.encode())
        run = subprocess.run([exe, "run"], cwd=root, capture_output=True)
        assert run.returncode == 0 and run.stdout.decode().splitlines() == ["8", "lib.add đếm"], run


def test_native_aliases(exe, work):
    subprocess.run([exe, "create", "cli", "aliases"], cwd=work, check=True)
    root = Path(work) / "aliases"
    with (root / "meo.toml").open("a") as manifest:
        manifest.write('\n[native]\nsource="bridge.h"\nheaders=["api.h"]\nunits=["api.c"]\n')
    (root / "bridge.h").write_text("/* Implemented in api.c */\n")
    (root / "api.h").write_text("""struct VendorPoint { int x; };
struct Opaque;
int vendor_read(struct VendorPoint);
int plain(int);
""")
    (root / "api.c").write_text("""int vendor_read(struct VendorPoint p) { return p.x; }
int plain(int value) { return value + 1; }
""")
    path = root / "src/aliases/main.meo"
    source = """module aliases;
import std.console { print };
extern "C" struct Sample as "struct VendorPoint" { c_int xValue as "x"; }
extern "C" struct Opaque;
extern "C" c_int readPoint(Sample pointValue) as "vendor_read";
extern "C" c_int plain(c_int valueData);
void main() {
    Sample pointValue = Sample(8);
    unsafe { print(plain(readPoint(pointValue))); }
}
"""
    path.write_bytes(source.encode())
    subprocess.run([exe, "build"], cwd=root, check=True)
    uri = test_uri(path)
    with _server(exe, root, dict(os.environ)) as client:
        _edit(client, uri, 1, source)

        def request(needle, new=None):
            params = {"textDocument": {"uri": uri}, "position": position(source, needle)}
            if new is None:
                return client.request("textDocument/prepareRename", params)
            return client.request("textDocument/rename", dict(params, newName=new))

        for needle in ("plain(", "Opaque;", "vendor_read", "VendorPoint"):
            assert "error" in request(needle), needle
            assert "error" in request(needle, "unrelated"), needle
        for version, (needle, old, new) in enumerate([
            ("readPoint(pointValue)", "readPoint", "sampleValue"),
            ("Sample as", "Sample", "LocalPoint"),
        ], 2):
            assert request(needle)["result"]["placeholder"] == old
            changes = request(needle, new)["result"]["documentChanges"]
            assert len(changes) == 1 and changes[0]["textDocument"] == dict(uri=uri, version=version-1)
            lines = source.splitlines(keepends=True)
            for edit in reversed(changes[0]["edits"]):
                start, end = edit["range"]["start"], edit["range"]["end"]
                assert start["line"] == end["line"] and edit["newText"] == new
                i, a, b = start["line"], start["character"], end["character"]
                assert lines[i][a:b] == old
                lines[i] = lines[i][:a] + new + lines[i][b:]
            assert "".join(lines) == source.replace(old, new), changes
            source = "".join(lines)
            _edit(client, uri, version, source)
    path.write_bytes(source.encode())
    run = subprocess.run([exe, "run"], cwd=root, capture_output=True, text=True)
    assert run.returncode == 0 and run.stdout.strip() == "9", run


def injected(exe, root, key, reason):
    path = root / "src/rename_demo/main.meo"
    uri = test_uri(path)
    os.environ[key] = "1"
    try:
        client = LspClient([exe, "lsp", "--stdio"], cwd=root)
    finally:
        del os.environ[key]
    try:
        client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {
            "textDocument": dict(uri=uri, languageId="meo", version=1, text=MAIN)})
        client.notification("textDocument/publishDiagnostics")
        for needle in ("add(", "outer;"):
            params = {"textDocument": {"uri": uri}, "position": position(MAIN, needle)}
            failure = client.request("textDocument/rename", dict(params, newName="sum"))
            assert reason in failure["error"]["message"] and "result" not in failure, failure
            assert client.request("textDocument/definition", params)["result"]
        assert path.read_bytes() == MAIN.encode()
        client.request("shutdown")
        client.send_notification("exit")
        assert client.wait_exit() == 0, client.stderr
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--inject", action="store_true")
    args = parser.parse_args()
    exe = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([exe, "create", "cli", "rename_demo"], cwd=work, check=True)
        root = Path(work) / "rename_demo"
        test_project(exe, root)
        test_native_aliases(exe, work)
        if args.inject:
            injected(exe, root, "MEO_LSP_FAIL_RENAME", "verification index")
            injected(exe, root, "MEO_LSP_TRUNCATE_INDEX", "complete")
    print("PASS semantic rename, rejection, preview and undo")


if __name__ == "__main__":
    main()
