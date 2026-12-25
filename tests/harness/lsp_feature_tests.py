#!/usr/bin/env python3
"""Scripted LSP navigation tests: definition, hover and document symbols."""

import argparse
import os
from pathlib import Path
from urllib.parse import unquote
import shutil
import subprocess
import sys
import tempfile

from lsp_client import LspClient


HELPER = """module lsp_features;

struct Point {
    int64 v_x;
    int64 v_y;
}

int64 add(int64 v_a, int64 v_b) {
    int64 v_sum = v_a + v_b;
    return v_sum;
}
"""

MAIN = (
    "module lsp_features;\r\n"
    "\r\n"
    "import std.console { print };\r\n"
    "\r\n"
    "int64 local_demo(Point v_point) {\r\n"
    "    int64 v_tổng = v_point.v_x + v_point.v_y;\r\n"
    "    return v_tổng;\r\n"
    "}\r\n"
    "\r\n"
    "void main() {\r\n"
    "    Point v_point = Point(4, 5);\r\n"
    "    int64 v_tổng = local_demo(v_point);\r\n"
    "    int64 v_added = add(1, 2);\r\n"
    "    int64 v_giá_trị = v_tổng + v_added;\r\n"
    "    print(v_giá_trị);\r\n"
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
        main_uri, helper_uri = test_uri(source), test_uri(helper)

        client = LspClient([str(compiler), "lsp", "--stdio"], cwd=project)
        initialize = client.request("initialize", {
            "processId": None,
            "rootUri": test_uri(project),
            "capabilities": {},
        })
        capabilities = initialize.get("result", {}).get("capabilities", {})
        if not all(capabilities.get(key) is True for key in
                   ("definitionProvider", "hoverProvider", "documentSymbolProvider")):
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

        local_pos = position(MAIN, "return v_tổng;", len("return "))
        definition = client.request("textDocument/definition", {
            "textDocument": {"uri": main_uri}, "position": local_pos,
        })
        location = definition.get("result")
        if not isinstance(location, dict) or \
                not unquote(location.get("uri", "")).replace("\\", "/").endswith(
                    "/lsp_features/src/lsp_features/main.meo"):
            raise RuntimeError(f"local definition did not return main.meo: {definition!r}")
        target_line = position(
            MAIN, "int64 v_tổng = v_point.v_x", len("int64 "))
        if location.get("range", {}).get("start") != target_line:
            raise RuntimeError(
                f"local definition targeted {location.get('range')!r}, expected {target_line!r}")

        hover = client.request("textDocument/hover", {
            "textDocument": {"uri": main_uri}, "position": local_pos,
        })
        value = hover.get("result", {}).get("contents", {}).get("value", "")
        if not all(part in value for part in ("int64", "v_tổng", "local", "local_demo")):
            raise RuntimeError(f"local hover lacks type/kind/owner: {hover!r}")

        member_pos = position(MAIN, "v_point.v_x", len("v_point."))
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
        if not all(part in member_value for part in ("int64", "v_x", "field", "Point")):
            raise RuntimeError(f"member hover lacks type/kind/owner: {member_hover!r}")

        call_pos = position(MAIN, "int64 v_added = add(1, 2);",
                            len("int64 v_added = "))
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
        if not {"main", "local_demo", "v_point", "v_tổng"} <= names:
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
        if not {"Point", "add", "v_x", "v_y", "v_sum"} <= helper_names:
            raise RuntimeError(f"helper.meo document symbols are incomplete: {helper_names!r}")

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
        if "v_tổng" not in after.get("result", {}).get("contents", {}).get("value", ""):
            raise RuntimeError(f"hover stopped working after restored edit: {after!r}")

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
