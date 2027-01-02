#!/usr/bin/env python3
"""Scripted stdio tests for the LSP server core: framing, lifecycle, documents."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os
import shutil
import subprocess
import sys
import tempfile

from tests.tooling.lsp.lsp_client import LspClient, LspClientError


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
    root = Path(tempfile.mkdtemp(prefix="meo lsp core café "))
    client = None
    try:
        created = subprocess.run(
            [str(compiler), "create", "cli", "lsp_core"], cwd=root,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if created.returncode:
            raise RuntimeError(f"create failed: {created.stderr}")
        project = root / "lsp_core"
        source = project / "src" / "lsp_core" / "main.meo"
        original = source.read_text(encoding="utf-8")
        original += "\nuint8 bits(uint64 n) { return (0o7 << n) & 0xFF; }\n"
        uri = test_uri(source)
        root_uri = test_uri(project)

        client = LspClient([str(compiler), "lsp", "--stdio"], cwd=project)
        initialize = client.request("initialize", {
            "processId": None,
            "rootUri": root_uri,
            "workspaceFolders": [{"uri": root_uri, "name": "lsp_core"}],
            "capabilities": {},
        })
        if "error" in initialize or "result" not in initialize:
            raise RuntimeError(f"initialize failed: {initialize!r}")
        package = TESTS.parent / "editors/vscode/package.json"
        expected = json.loads(package.read_text(encoding="utf8"))["version"]
        if initialize["result"].get("serverInfo", {}).get("version") != expected:
            raise RuntimeError("installed language server and extension versions differ")
        capabilities = initialize["result"].get("capabilities", {})
        sync = capabilities.get("textDocumentSync")
        if not isinstance(sync, dict) or sync.get("change") != 1 or not sync.get("openClose"):
            raise RuntimeError(f"server did not advertise full sync: {capabilities!r}")
        if capabilities.get("positionEncoding") != "utf-16":
            raise RuntimeError(f"server did not select UTF-16 positions: {capabilities!r}")
        client.send_notification("initialized", {})

        client.send_notification("textDocument/didOpen", {
            "textDocument": {"uri": uri, "languageId": "meo", "version": 0,
                             "text": original.replace("0o7 << n", "0o7 << 8")},
        })
        invalid = client.notification("textDocument/publishDiagnostics",
                                      lambda m: m["params"].get("uri") == uri)
        assert "invalid shift count" in invalid["params"]["diagnostics"][0]["message"], invalid
        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": 1}, "contentChanges": [{"text": original}],
        })
        opened = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == uri)
        if opened["params"].get("version") != 1 or opened["params"].get("diagnostics"):
            raise RuntimeError(f"valid didOpen did not publish clean version 1: {opened!r}")

        broken = (
            "module lsp_core;\n"
            "void main() {\n"
            "    /* 😀 */ int64 badValue = missing_value;\n"
            "}\n"
        )
        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": 2},
            "contentChanges": [{"text": broken}],
        })
        changed = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == uri and
            message.get("params", {}).get("version") == 2)
        diagnostics = changed["params"].get("diagnostics", [])
        if not diagnostics or changed["params"].get("version") != 2:
            raise RuntimeError(f"broken didChange did not publish diagnostics: {changed!r}")
        first = diagnostics[0]
        if first.get("source") != "meo" or first.get("severity") != 1:
            raise RuntimeError(f"diagnostic fields are incomplete: {first!r}")
        if not first.get("message"):
            raise RuntimeError("diagnostic message is empty")
        byte_offset = broken.encode("utf-8").index(b"missing_value")
        prefix = broken.encode("utf-8")[:byte_offset].decode("utf-8")
        expected_line = prefix.count("\n")
        expected_character = len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2
        start = first.get("range", {}).get("start", {})
        if start.get("line") != expected_line or start.get("character") != expected_character:
            raise RuntimeError(
                f"UTF-16 diagnostic position mismatch: {start!r} != "
                f"{(expected_line, expected_character)!r} for {first!r}")

        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": 3},
            "contentChanges": [{"text": original}],
        })
        fixed = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == uri and
            message.get("params", {}).get("version") == 3)
        if fixed["params"].get("diagnostics"):
            raise RuntimeError(f"fixed didChange did not clear diagnostics: {fixed!r}")
        client.send_notification("textDocument/didSave", {
            "textDocument": {"uri": uri},
            "text": original,
        })
        saved = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == uri and
            message.get("params", {}).get("version") == 3 and
            not message.get("params", {}).get("diagnostics"))
        if saved["params"].get("version") != 3:
            raise RuntimeError(f"didSave did not republish clean diagnostics: {saved!r}")

        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": 4},
            "contentChanges": [{"text": broken}],
        })
        client.send_notification("textDocument/didChange", {
            "textDocument": {"uri": uri, "version": 5},
            "contentChanges": [{"text": original}],
        })
        latest = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == uri and
            message.get("params", {}).get("version") == 5)
        if latest["params"].get("diagnostics"):
            raise RuntimeError(f"latest edit did not win: {latest!r}")
        # No older publication may appear after version 5.
        try:
            extra = client._receive_new(timeout=0.2)
        except Exception:
            extra = None
        if extra and extra.get("method") == "textDocument/publishDiagnostics" and \
                extra.get("params", {}).get("uri") == uri and \
                extra.get("params", {}).get("version", 99) <= 5:
            raise RuntimeError(f"stale diagnostics arrived after version 5: {extra!r}")
        if extra:
            client._pending.appendleft(extra)

        invalid = [
            "void main() { break; }",
            "void main() { rethrow; }",
            "void main() { throw 7; }",
            "int64 choose(bool bValue) { if (bValue) { return 1; } } void main() {}",
            "void main() { int8 nValue = -129; }",
            "void main() { bool bValue = true < false; }",
            "void main() { switch (1) { case 0: break; case -0: break; } }",
            "void main() { int64 nValue = null; }",
            "void main() { int64? xValue = null; int64 yValue = xValue + 1; }",
            "void main() { bool? bValue = null; if (bValue) {} }",
            "T id<T : value>(T xValue) { return xValue; } void main() { int64? nValue; int64 yValue = id<int64>(nValue); }",
        ]
        last_version = 5 + 2 * len(invalid)
        for version in range(6, last_version + 1):
            text = ("module lsp_core;\n" + invalid[(version - 6) // 2]
                    if version % 2 == 0 else original)
            if version == last_version:
                text = ("module lsp_core; T id<T : value>(T xValue) { return xValue; } "
                        "void main() { bool bValue = true; bool yValue = id<bool>(bValue); }")
            client.send_notification("textDocument/didChange", {
                "textDocument": {"uri": uri, "version": version},
                "contentChanges": [{"text": text}],
            })
            repeated = client.notification(
                "textDocument/publishDiagnostics",
                lambda message, wanted=version:
                message.get("params", {}).get("uri") == uri and
                message.get("params", {}).get("version") == wanted)
            diagnostics = repeated.get("params", {}).get("diagnostics", [])
            if bool(diagnostics) != (version % 2 == 0):
                raise RuntimeError(
                    f"repeated edit version {version} published wrong diagnostics: {repeated!r}")

        client.send_notification("textDocument/didClose", {
            "textDocument": {"uri": uri},
        })
        closed = client.notification(
            "textDocument/publishDiagnostics",
            lambda message: message.get("params", {}).get("uri") == uri and
            not message.get("params", {}).get("diagnostics"))
        if closed["params"].get("version") != last_version:
            raise RuntimeError(f"didClose did not clear the last version: {closed!r}")

        missing = client.request("workspace/doesNotExist", {})
        if "error" not in missing or missing["error"].get("code") != -32601:
            raise RuntimeError(f"unknown request did not return MethodNotFound: {missing!r}")

        shutdown = client.request("shutdown", None)
        if "error" in shutdown or shutdown.get("result") is not None:
            raise RuntimeError(f"shutdown failed: {shutdown!r}")
        client.send_notification("exit", None)
        code = client.wait_exit()
        if code != 0:
            raise RuntimeError(f"clean LSP exit returned {code}; stderr={client.stderr!r}")
        client.close()
        client = None

        # A second process covers preprocessing errors and the exit-without-shutdown code.
        client = LspClient([str(compiler), "lsp", "--stdio"], cwd=project)
        client.send_raw(b"Content-Length: 1\r\n\r\n{")
        parse_error = client.receive()
        if "error" not in parse_error or parse_error["error"].get("code") != -32700:
            raise RuntimeError(f"malformed JSON did not return ParseError: {parse_error!r}")
        client.send_notification("exit", None)
        if client.wait_exit() != 1:
            raise RuntimeError("exit without shutdown did not return exit code 1")
        client.close()
        client = None

        help_result = subprocess.run(
            [str(compiler), "lsp", "--help"], cwd=project,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if help_result.returncode or "usage: meo lsp --stdio" not in help_result.stdout:
            raise RuntimeError(f"lsp --help failed: {help_result!r}")
        invalid = subprocess.run(
            [str(compiler), "lsp"], cwd=project,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        if invalid.returncode != 2 or "usage: meo lsp --stdio" not in invalid.stderr:
            raise RuntimeError(f"invalid lsp invocation was accepted: {invalid!r}")
    finally:
        if client is not None:
            client.close()
        shutil.rmtree(root, ignore_errors=True)
    print("PASS LSP server core framing, documents and diagnostics")


if __name__ == "__main__":
    main()
