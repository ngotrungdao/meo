#!/usr/bin/env python3
"""Scripted LSP navigation tests: definition, hover and document symbols."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


import argparse
import os
from urllib.parse import unquote
import shutil
import subprocess
import sys
import tempfile

from tests.tooling.lsp.lsp_client import LspClient


HELPER = """module lsp_features;

class Point {
    int64 xValue;
    int64 yValue;
    constructor(int64 leftValue, int64 rightValue) {
        this.xValue = leftValue;
        this.yValue = rightValue;
    }
}

int64 add(int64 aValue, int64 bValue) {
    int64 sumValue = aValue + bValue;
    return sumValue;
}
"""

MAIN = (
    "module lsp_features;\r\n"
    "\r\n"
    "import std.console { print };\r\n"
    "\r\n"
    "int64 local_demo(weak Point pointView) {\r\n"
    "    int64 tổng = (pointView?.xValue ?? 0) + (pointView?.yValue ?? 0);\r\n"
    "    return tổng;\r\n"
    "}\r\n"
    "\r\n"
    "void main() {\r\n"
    "    own Point pointOwner = new Point(4, 5); weak Point pointView = &pointOwner;\r\n"
    "    int64 tổng = local_demo(pointView);\r\n"
    "    int64 addedValue = add(1, 2);\r\n"
    "    int64 giá_trị = tổng + addedValue;\r\n"
    "    print(giá_trị);\r\n"
    "}\r\n"
)


def position(text, needle, offset=0):
    start = text.index(needle) + offset
    prefix = text[:start]
    line = prefix.count("\n")
    character = len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2
    return {"line": line, "character": character}


def test_uri(path):
    uri = path.as_uri()
    if os.name == "nt" and uri.startswith("file:///") and len(uri) > 9 and \
            uri[8].isalpha() and uri[9] == ":":
        uri = uri[:8] + uri[8].lower() + "%3A" + uri[10:]
    return uri


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    args = parser.parse_args()
    compiler = args.compiler.resolve()
    root = Path(tempfile.mkdtemp(prefix="meo lsp feature café "))
    client = None
    try:
        create = subprocess.run(
            [str(compiler), "create", "cli", "lsp_features"], cwd=root,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if create.returncode:
            raise RuntimeError(f"create failed: {create.stderr}")
        project = root / "lsp_features"
        source = project / "src" / "lsp_features" / "main.meo"
        helper = source.parent / "helper.meo"
        source.write_bytes(MAIN.encode("utf-8"))
        helper.write_bytes(HELPER.encode("utf-8"))
        closed = source.parent.parent / "closed" / "lib.meo"
        closed.parent.mkdir()
        closed.write_text("module closed; int64 add() { return 1; }", encoding="utf-8")
        subprocess.run([compiler, "build"], cwd=project, check=True)
        main_uri, helper_uri = test_uri(source), test_uri(helper)

        client = LspClient([str(compiler), "lsp", "--stdio"], cwd=project)
        initialize = client.request("initialize", {
            "processId": None,
            "rootUri": test_uri(project),
            "capabilities": {},
        })
        capabilities = initialize.get("result", {}).get("capabilities", {})
        if not all(capabilities.get(key) is True for key in
                   ("definitionProvider", "hoverProvider", "documentSymbolProvider",
                    "referencesProvider", "documentHighlightProvider", "workspaceSymbolProvider")):
            raise RuntimeError(f"navigation capabilities missing: {capabilities!r}")
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {
            "textDocument": {"uri": main_uri, "languageId": "meo",
                             "version": 1, "text": MAIN},
        })
        opened = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == main_uri and
            message.get("params", {}).get("version") == 1)
        if opened.get("params", {}).get("diagnostics"):
            raise RuntimeError(f"navigation fixture did not compile cleanly: {opened!r}")

        local_pos = position(MAIN, "return tổng;", len("return "))
        definition = client.request("textDocument/definition", {
            "textDocument": {"uri": main_uri}, "position": local_pos,
        })
        location = definition.get("result")
        if not isinstance(location, dict) or \
                not unquote(location.get("uri", "")).replace("\\", "/").endswith(
                    "/lsp_features/src/lsp_features/main.meo"):
            raise RuntimeError(f"local definition did not return main.meo: {definition!r}")
        target_line = position(
            MAIN, "int64 tổng = (pointView?.xValue", len("int64 "))
        if location.get("range", {}).get("start") != target_line:
            raise RuntimeError(
                f"local definition targeted {location.get('range')!r}, expected {target_line!r}")

        hover = client.request("textDocument/hover", {
            "textDocument": {"uri": main_uri}, "position": local_pos,
        })
        value = hover.get("result", {}).get("contents", {}).get("value", "")
        if not all(part in value for part in ("int64", "tổng", "local", "local_demo")):
            raise RuntimeError(f"local hover lacks type/kind/owner: {hover!r}")

        member_pos = position(MAIN, "pointView?.xValue", len("pointView?."))
        member = client.request("textDocument/definition", {
            "textDocument": {"uri": main_uri}, "position": member_pos,
        })
        member_location = member.get("result")
        if not isinstance(member_location, dict) or \
                not unquote(member_location.get("uri", "")).replace("\\", "/").endswith(
                    "/lsp_features/src/lsp_features/helper.meo"):
            raise RuntimeError(f"member definition did not cross files: {member!r}")
        if member_location.get("range", {}).get("start", {}).get("line") != 3:
            raise RuntimeError(f"member definition targeted the wrong field: {member!r}")
        member_hover = client.request("textDocument/hover", {
            "textDocument": {"uri": main_uri}, "position": member_pos,
        })
        member_value = member_hover.get("result", {}).get("contents", {}).get("value", "")
        if not all(part in member_value for part in ("int64", "xValue", "field", "Point")):
            raise RuntimeError(f"member hover lacks type/kind/owner: {member_hover!r}")

        call_pos = position(MAIN, "int64 addedValue = add(1, 2);",
                            len("int64 addedValue = "))
        call_definition = client.request("textDocument/definition", {
            "textDocument": {"uri": main_uri}, "position": call_pos,
        })
        call_location = call_definition.get("result")
        if not isinstance(call_location, dict) or \
                not unquote(call_location.get("uri", "")).replace("\\", "/").endswith(
                    "/lsp_features/src/lsp_features/helper.meo"):
            raise RuntimeError(f"function definition did not cross files: {call_definition!r}")
        call_hover = client.request("textDocument/hover", {
            "textDocument": {"uri": main_uri}, "position": call_pos,
        })
        call_value = call_hover.get("result", {}).get("contents", {}).get("value", "")
        if not all(part in call_value for part in ("int64", "add", "function")):
            raise RuntimeError(f"function hover lacks typed information: {call_hover!r}")

        symbols = client.request("textDocument/documentSymbol", {
            "textDocument": {"uri": main_uri},
        }).get("result", [])
        names = {item.get("name") for item in symbols}
        if not {"main", "local_demo", "pointOwner", "tổng"} <= names:
            raise RuntimeError(f"main.meo document symbols are incomplete: {names!r}")
        if any(item.get("location", {}).get("uri") != main_uri for item in symbols):
            raise RuntimeError("document symbols leaked another file's locations")

        client.send_notification("textDocument/didOpen", {
            "textDocument": {"uri": helper_uri, "languageId": "meo",
                             "version": 1, "text": HELPER},
        })
        helper_opened = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == helper_uri and
            message.get("params", {}).get("version") == 1)
        if helper_opened.get("params", {}).get("diagnostics"):
            raise RuntimeError(f"helper file did not compile cleanly: {helper_opened!r}")
        helper_symbols = client.request("textDocument/documentSymbol", {
            "textDocument": {"uri": helper_uri},
        }).get("result", [])
        helper_names = {item.get("name") for item in helper_symbols}
        if not {"Point", "add", "xValue", "yValue", "sumValue"} <= helper_names:
            raise RuntimeError(f"helper.meo document symbols are incomplete: {helper_names!r}")

        def search(query):
            return client.request("workspace/symbol", {"query": query})["result"]

        def references(uri, text, needle, include=True):
            return client.request("textDocument/references", {
                "textDocument": {"uri": uri}, "position": position(text, needle),
                "context": {"includeDeclaration": include}})["result"]

        def highlights(uri, text, needle):
            return client.request("textDocument/documentHighlight", {
                "textDocument": {"uri": uri}, "position": position(text, needle)})["result"]

        matches = search("add")
        assert [i["name"] for i in matches] == ["add", "add"], matches
        assert "closed/lib.meo" in matches[0]["location"]["uri"], matches
        assert not search("sumValue")
        refs = references(main_uri, MAIN, "add(1")
        assert [r["uri"] for r in refs] == [helper_uri, main_uri], refs
        assert references(helper_uri, HELPER, "add(", False) == refs[1:]
        assert len(highlights(main_uri, MAIN, "add(1")) == 1
        assert len(highlights(helper_uri, HELPER, "aValue")) == 2
        local = highlights(main_uri, MAIN, "tổng")
        assert len(local) == 2 and local[0]["range"] == {
            "start": position(MAIN, "tổng"), "end": position(MAIN, "tổng", len("tổng"))}, local
        field_refs = references(helper_uri, HELPER, "xValue")
        assert [(item["uri"], item["range"]["start"]) for item in field_refs] == [
            (helper_uri, position(HELPER, "xValue;")),
            (helper_uri, position(HELPER, "xValue =")),
            (main_uri, member_pos),
        ], field_refs

        # A cancellation notification must not disturb the session.
        client.send_notification("$/cancelRequest", {"id": 9999})
        broken = "module lsp_features;\r\nvoid main() {\r\n  missing();\r\n}\r\n"
        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": main_uri, "version": 2},
            "contentChanges": [{"text": broken}],
        })
        changed = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == main_uri and
            message.get("params", {}).get("version") == 2)
        if not changed.get("params", {}).get("diagnostics"):
            raise RuntimeError(f"invalid edit did not replace diagnostics: {changed!r}")
        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": main_uri, "version": 3},
            "contentChanges": [{"text": MAIN}],
        })
        restored = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == main_uri and
            message.get("params", {}).get("version") == 3)
        if restored.get("params", {}).get("diagnostics"):
            raise RuntimeError(f"restored edit did not clear diagnostics: {restored!r}")
        after = client.request("textDocument/hover", {
            "textDocument": {"uri": main_uri}, "position": local_pos,
        })
        if "tổng" not in after.get("result", {}).get("contents", {}).get("value", ""):
            raise RuntimeError(f"hover stopped working after restored edit: {after!r}")

        def update(uri, version, text):
            doc = {"uri": uri, "version": version}
            if version == 1:
                doc.update(languageId="meo", text=text)
                client.send_notification("textDocument/didOpen", {"textDocument": doc})
            else:
                client.send_notification("textDocument/didChange", {
                    "textDocument": doc, "contentChanges": [{"text": text}]})

        def diagnostics(uri, version):
            return client.notification("textDocument/publishDiagnostics",
                lambda msg: msg["params"]["uri"] == uri and
                msg["params"]["version"] == version)["params"]["diagnostics"]

        def require_symbol(uri, name):
            reply = client.request("textDocument/documentSymbol", {"textDocument": {"uri": uri}})
            if name not in {item["name"] for item in reply["result"]}:
                raise RuntimeError(f"missing {name}: {reply!r}")

        update(helper_uri, 2, HELPER.replace("int64 add(", "int64 sub("))
        errors = diagnostics(main_uri, 3)
        if not errors or "'add'" not in errors[0]["message"]:
            raise RuntimeError(f"caller did not see unsaved rename: {errors!r}")
        update(helper_uri, 3, HELPER)
        if diagnostics(main_uri, 3):
            raise RuntimeError("caller diagnostics survived repair")

        added = source.parent / "added.meo"
        extra = "module lsp_features;\nint64 added() { return 7; }\n"
        added.write_bytes(extra.encode())
        added_uri = test_uri(added)
        update(added_uri, 1, extra)
        require_symbol(added_uri, "added")
        edited = MAIN.replace("add(1, 2)", "added()")
        update(main_uri, 4, edited)
        if diagnostics(main_uri, 4):
            raise RuntimeError("new source was invisible")
        target = client.request("textDocument/definition", {
            "textDocument": {"uri": main_uri}, "position": position(edited, "added()")})
        if target["result"]["uri"] != added_uri:
            raise RuntimeError(f"wrong new source definition: {target!r}")
        source.write_bytes(edited.encode())
        subprocess.run([compiler, "check"], cwd=project, check=True)

        test = source.parent.parent / "lsp_features_test" / "main.meo"
        test.parent.mkdir()
        body = "module lsp_features_test;\npublic bool test_it() {\n    return missing();\n}\n"
        test.write_bytes(body.encode())
        test_doc = test_uri(test)
        update(test_doc, 1, body)
        errors = diagnostics(test_doc, 1)
        cli = subprocess.run([compiler, "test"], cwd=project, capture_output=True)
        if (cli.returncode != 1 or not errors or
                errors[0]["range"]["start"] != position(body, "missing") or
                ("main.meo:3: " + errors[0]["message"]).encode() not in cli.stderr):
            raise RuntimeError(f"test diagnostics differ: {errors!r} {cli.stderr!r}")
        update(test_doc, 2, body.replace("missing()", "true"))
        if diagnostics(test_doc, 2):
            raise RuntimeError("unsaved test repair failed")
        require_symbol(test_doc, "test_it")

        def watched(*events):
            client.send_notification("workspace/didChangeWatchedFiles", {
                "changes": [{"uri": test_uri(path), "type": kind} for path, kind in events]})

        def batch():
            # A response orders all synchronous diagnostic notifications before it.
            client.request("textDocument/documentSymbol", {"textDocument": {"uri": main_uri}})
            messages = {}
            while client._pending:
                msg = client.receive()
                if msg.get("method") == "textDocument/publishDiagnostics":
                    params = msg["params"]
                    messages[params["uri"]] = params["diagnostics"]
            return messages

        batch()
        other = test.parent.parent / "other_test" / "main.meo"
        other.parent.mkdir()
        other_text = ("module other_test;\nimport lsp_features { added };\n"
                      "public bool test_other() { return added() == 7; }\n")
        other.write_bytes(other_text.encode())
        other_uri = test_uri(other)
        extra = extra.replace("int64 added", "public int64 added")
        added.write_bytes(extra.encode())
        update(added_uri, 2, extra)
        update(other_uri, 1, other_text)
        require_symbol(other_uri, "test_other")
        target = client.request("textDocument/definition", {
            "textDocument": {"uri": other_uri}, "position": position(other_text, "added()")})
        if target["result"]["uri"] != added_uri:
            raise RuntimeError(f"test import targeted {target!r}")
        cross = references(added_uri, extra, "added()")
        assert {r["uri"] for r in cross} == {added_uri, main_uri, other_uri}, cross
        alias = other_text.replace("{ added }", "as lib").replace("added()", "lib.added()")
        update(other_uri, 2, alias)
        assert not diagnostics(other_uri, 2)
        assert references(other_uri, alias, "added()")[0]["uri"] == added_uri
        alias_refs = references(other_uri, alias, "lib.added")
        assert [r["range"]["start"] for r in alias_refs] == [
            position(alias, "lib;"), position(alias, "lib.added")], alias_refs
        assert all(r["uri"] == other_uri for r in alias_refs)
        assert references(other_uri, alias, "lib;", False) == alias_refs[1:]
        assert len(highlights(other_uri, alias, "lib;")) == 2
        binding = client.request("textDocument/definition", {
            "textDocument": {"uri": other_uri}, "position": position(alias, "lib.added")})
        assert binding["result"] == alias_refs[0], binding
        unused = test.parent.parent / "unused" / "lib.meo"
        unused.parent.mkdir()
        standalone = "module unused;\npublic int64 answer() { return 42; }\n"
        unused.write_bytes(standalone.encode())
        unused_uri = test_uri(unused)
        update(unused_uri, 1, standalone)
        batch()
        example = standalone + """
alias Compute = int64 Function(int64);
exception LookupError { int64 codeValue; }
record Ticket { int64 idValue; }
void queued() { own Channel<Ticket> queue = new Channel<Ticket>(1, 64); }
class Left { int64 xValue; }
class Right { int64 xValue; }
class A { int64 read(int64 xValue) { return xValue; } }
class B { int64 read(int64 xValue) { return xValue; } }
T identity<T : value>(T itemValue) { return itemValue; }
int64 use(weak Left aView, weak Right bView) {
    own A aOwner = new A();
    own B bOwner = new B();
    return identity(aView?.xValue ?? 0) + identity(bView?.xValue ?? 0) + aOwner.read(1) + bOwner.read(2);
}
"""
        update(unused_uri, 2, example)
        assert not diagnostics(unused_uri, 2)
        for name, kind in (("Compute", "alias"), ("LookupError", "exception"),
                           ("Ticket", "record"), ("Left", "class")):
            hover = client.request("textDocument/hover", {
                "textDocument": {"uri": unused_uri}, "position": position(example, name, 1),
            })
            detail = hover.get("result", {}).get("contents", {}).get("value", "")
            assert f"kind: {kind}" in detail and "kind: struct" not in detail, hover
        fields = references(unused_uri, example, "xValue")
        assert len(fields) == 2 and fields[1]["range"]["start"] == position(example, "aView?.xValue", len("aView?.")), fields
        assert len(references(unused_uri, example, "xValue)")) == 2
        methods = references(unused_uri, example, "read(")
        assert len(methods) == 2 and methods[1]["range"]["start"] == position(example, "read(1"), methods
        generic = references(unused_uri, example, "identity(")
        assert len(generic) == 3, generic
        update(main_uri, 5, broken)
        result = batch()
        if not result[main_uri] or result[test_doc] or result[unused_uri]:
            raise RuntimeError(f"independent modules affected by broken entry: {result!r}")
        require_symbol(unused_uri, "answer")
        assert search("answer")
        client.notification("window/logMessage", lambda m: "partial" in m["params"]["message"])
        require_symbol(test_doc, "test_it")
        update(main_uri, 6, edited)
        update(added_uri, 3, extra.replace("added", "removed"))
        result = batch()
        if not result[other_uri] or not result[main_uri]:
            raise RuntimeError(f"missing dependent errors: {result!r}")
        client.send_notification("textDocument/didClose", {"textDocument": {"uri": added_uri}})
        result = batch()
        if result[other_uri] or result[main_uri] or result[added_uri]:
            raise RuntimeError(f"discard did not restore dependencies: {result!r}")

        assert len(search("added")) == 1
        moved = unused.parent / "moved.meo"
        added.rename(moved)
        watched((added, 3), (moved, 1))
        if not batch()[main_uri]:
            raise RuntimeError("move left stale declaration")
        renamed = source.parent / "renamed.meo"
        moved.rename(renamed)
        watched((moved, 3), (renamed, 1))
        if batch()[main_uri]:
            raise RuntimeError("new module membership not detected")
        matches = search("added")
        assert len(matches) == 1 and "renamed.meo" in matches[0]["location"]["uri"], matches
        renamed.write_bytes(extra.replace("added", "changed").encode())
        watched((renamed, 2))
        if not batch()[other_uri]:
            raise RuntimeError("external change missed by dependent test")
        renamed.write_bytes(extra.encode())
        client.send_notification("textDocument/didSave", {"textDocument": {"uri": main_uri}})
        if batch()[other_uri]:
            raise RuntimeError("save did not refresh imported sources")
        manifest = project / "meo.toml"
        saved = manifest.read_bytes()
        manifest.write_bytes(b"[invalid")
        watched((manifest, 2))
        result = batch()
        if not all("meo.toml" in result[uri][0]["message"]
                   for uri in (main_uri, test_doc, other_uri, unused_uri)):
            raise RuntimeError(f"broken manifest not reported: {result!r}")
        manifest.write_bytes(saved)
        watched((manifest, 2))
        if any(batch().values()):
            raise RuntimeError("manifest recovery lost unsaved buffers")
        require_symbol(test_doc, "test_it")
        subprocess.run([compiler, "check"], cwd=project, check=True)

        # Switch the entry to a library. A real main is still required when
        # the same package switches back to application mode.
        lib = edited.replace("void main()", "public void run_demo()")
        source.write_bytes(lib.encode())
        manifest.write_bytes(saved.replace(b'"application"', b'"library"'))
        update(main_uri, 7, lib)
        watched((manifest, 2))
        if batch()[main_uri]:
            raise RuntimeError("library incorrectly required main")
        require_symbol(main_uri, "run_demo")
        subprocess.run([compiler, "check"], cwd=project, check=True)
        manifest.write_bytes(saved)
        watched((manifest, 2))
        application_errors = batch()[main_uri]
        cli = subprocess.run([compiler, "check"], cwd=project, capture_output=True)
        if cli.returncode != 1 or b"main" not in cli.stderr or not application_errors:
            raise RuntimeError(f"application entry mismatch: {application_errors} {cli.stderr}")
        unused.unlink()
        watched((unused, 3))
        if batch()[unused_uri]:
            raise RuntimeError("deleted source retained diagnostics")

        assert not search("answer")
        assert search("add")
        shutdown = client.request("shutdown", None)
        if "error" in shutdown or shutdown.get("result") is not None:
            raise RuntimeError(f"shutdown failed: {shutdown!r}")
        client.send_notification("exit", None)
        if client.wait_exit() != 0:
            raise RuntimeError("LSP feature session did not exit cleanly")
    finally:
        if client is not None:
            client.close()
        shutil.rmtree(root, ignore_errors=True)
    print("PASS LSP navigation definition, hover and document symbols")


if __name__ == "__main__":
    main()
