"""Bounded real-project LSP reuse and cancellation regression."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import json
import os
import statistics
import subprocess
import sys
import tempfile
import time

from tests.language.expression_cases import expression_cases, lifetime_cases
from tests.tooling.lsp.lsp_feature_tests import LspClient, MAIN, HELPER, position, test_uri


def resident_kib(process):
    if os.name == "nt":
        import ctypes as c
        class Memory(c.Structure):
            _fields_ = [("size", c.c_uint32), ("faults", c.c_uint32),
                        ("peak", c.c_size_t), ("working", c.c_size_t),
                        ("rest", c.c_size_t * 6)]
        info = Memory()
        if not c.windll.psapi.GetProcessMemoryInfo(
                c.c_void_p(int(process._handle)), c.byref(info), c.sizeof(info)):
            raise c.WinError()
        return info.working // 1024
    status = Path(f"/proc/{process.pid}/status")
    if status.exists():
        return int(status.read_text().split("VmRSS:")[1].split()[0])
    if sys.platform == "darwin":
        return int(subprocess.check_output(["/bin/ps", "-o", "rss=", "-p", str(process.pid)]))
    return None


def frame(method, params, **fields):
    body = json.dumps(dict(jsonrpc="2.0", method=method, params=params, **fields)).encode()
    return b"Content-Length: %d\r\n\r\n" % len(body) + body


def exercise(exe, root, doc, params, fail=False):
    client = LspClient([exe, "lsp", "--stdio"], cwd=root)
    diagnostics = "textDocument/publishDiagnostics"
    hover = "textDocument/hover"
    opened = {"textDocument": dict(doc, version=1, languageId="meo", text=MAIN)}

    def change(version):
        return frame("textDocument/didChange", {
            "textDocument": dict(doc, version=version),
            "contentChanges": [{"text": MAIN + f"// {version}\n"}]})

    try:
        client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", opened)
        initial = client.notification(diagnostics)["params"]["diagnostics"]
        if fail:
            expected = ("analysis did not produce a decision" if os.getenv("MEO_LSP_FAIL_CAPTURE")
                        else "out of memory caching analysis")
            assert expected in initial[0]["message"], initial
            assert client.request(hover, params)["error"]["code"] == -32603
        else:
            assert not initial
            for method, fields in [("workspace/symbol", {"query": "add"}),
                                   ("textDocument/semanticTokens/full", params),
                                   ("textDocument/inlayHint", params),
                                   ("textDocument/formatting", params),
                                   ("textDocument/codeAction", params),
                                   ("textDocument/prepareRename", params),
                                   ("textDocument/rename", dict(params, newName="sum")),
                                   ("textDocument/completion", params),
                                   ("textDocument/signatureHelp", params),
                                   ("textDocument/documentHighlight", params),
                                   ("textDocument/references", dict(params, context={"includeDeclaration": True}))]:
                client.send_raw(frame(method, fields, id=50) + frame("$/cancelRequest", {"id": 50}))
                assert client.response(50)["error"]["code"] == -32800
            client.send_raw(frame(hover, params, id="a") +
                            frame("$/cancelRequest", {"id": "a"}) +
                            frame(hover, params, id=52) + change(2) + change(3) + change(2))
            assert client.response("a")["error"]["code"] == -32800
            assert client.response(52)["error"]["code"] == -32801
            assert client.notification(diagnostics)["params"]["version"] == 3
            tail = frame("textDocument/didClose", {"textDocument": doc})
            client.send_raw(frame(hover, params, id=53) + tail[:10])
            assert client.response(53)["result"]
            client.send_raw(tail[10:])
            assert client.notification(diagnostics)["params"]["version"] == 3
            client.send_notification("textDocument/didOpen", opened)
            assert client.notification(diagnostics)["params"]["version"] == 1
            client.send_raw(frame(hover, params, id=54) + tail)
            assert client.response(54)["error"]["code"] == -32801
            assert not client.notification(diagnostics)["params"]["diagnostics"]
        client.request("shutdown")
        assert not client._pending, client._pending
        client.send_notification("exit")
        assert client.wait_exit() == 0, client.stderr
    finally:
        client.close()
    assert client.stderr.count("meo lsp: analysis call") == (2 if fail else 3), client.stderr


def expression_diagnostics(exe, root, doc):
    """Use the same complete programs as the check-only and project tests."""
    client = LspClient([exe, "lsp", "--stdio"], cwd=root)
    try:
        client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {
            "textDocument": dict(doc, version=1, languageId="meo", text=MAIN)})
        publish = "textDocument/publishDiagnostics"
        assert not client.notification(publish)["params"]["diagnostics"]
        cases = [*lifetime_cases(), *expression_cases()]
        for version, (name, body, error) in enumerate(cases + [("repair", "", None)], 2):
            text = "module lsp_features;\n" + body if error else MAIN
            client.send_notification("textDocument/didChange", {
                "textDocument": dict(doc, version=version), "contentChanges": [{"text": text}]})
            result = client.notification(publish)["params"]
            diagnostics = result["diagnostics"]
            if result["version"] != version or bool(diagnostics) != bool(error):
                raise RuntimeError((name, result))
            if error and (error not in diagnostics[0]["message"] or
                          diagnostics[0]["range"]["start"]["line"] != 1):
                raise RuntimeError((name, error, result))
        client.request("shutdown")
        client.send_notification("exit")
        assert client.wait_exit() == 0, client.stderr
        print("PASS expression diagnostics and repair", len(cases))
    finally:
        client.close()


def checkpoints(exe, root, doc, params):
    os.environ["MEO_LSP_CHECKPOINTS"] = "1"
    client = LspClient([exe, "lsp", "--stdio"], cwd=root)
    try:
        client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {
            "textDocument": dict(doc, version=1, languageId="meo", text=MAIN)})
        client.notification("test/analysis")
        request = client.send_request("workspace/symbol", {"query": "add"})
        client.notification("textDocument/publishDiagnostics")
        client.notification("test/navigation")
        client.send_notification("$/cancelRequest", {"id": request})
        assert client.response(request)["error"]["code"] == -32800
        for method, offset in [("signatureHelp", 4), ("hover", 0)]:
            request = client.send_request("textDocument/" + method, {
                "textDocument": doc, "position": position(MAIN, "add(1", offset)})
            client.notification("test/navigation")
            client.send_notification("$/cancelRequest", {"id": request})
            assert client.response(request)["error"]["code"] == -32800
        request = client.send_request("textDocument/rename", dict(params, newName="sum"))
        client.notification("test/navigation")
        client.send_notification("$/cancelRequest", {"id": request})
        assert client.response(request)["error"]["code"] == -32800
        request = client.send_request("textDocument/completion", params)
        client.notification("test/navigation")
        client.send_notification("textDocument/didChange", {
            "textDocument": dict(doc, version=2), "contentChanges": [{"text": "broken"}]})
        assert client.response(request)["error"]["code"] == -32801
        client.notification("test/analysis")
        client.send_notification("textDocument/didClose", {"textDocument": doc})
        cleared = client.notification("textDocument/publishDiagnostics")["params"]
        assert cleared["version"] == 2 and not cleared["diagnostics"]
        client.request("shutdown")
        assert not client._pending
        client.send_notification("exit")
        assert client.wait_exit() == 0, client.stderr
    finally:
        client.close()
        del os.environ["MEO_LSP_CHECKPOINTS"]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--fail-key", action="store_true")
    args = parser.parse_args()
    exe = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([exe, "create", "cli", "lsp_features"], cwd=work, check=True)
        root = Path(work) / "lsp_features"
        source = root / "src/lsp_features/main.meo"
        source.write_bytes(MAIN.encode())
        source.with_name("helper.meo").write_bytes(HELPER.encode())
        subprocess.run([exe, "build"], cwd=root, check=True)
        os.environ["MEO_LSP_TRACE_ANALYSIS"] = "1"
        client = LspClient([exe, "lsp", "--stdio"], cwd=root)
        doc = {"uri": test_uri(source)}
        params = {"textDocument": doc, "position": position(MAIN, "add(1")}
        edits, hovers = [], []
        try:
            client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
            client.send_notification("initialized", {})
            client.send_notification("textDocument/didOpen", {
                "textDocument": dict(doc, version=1, languageId="meo", text=MAIN)})
            client.notification("textDocument/publishDiagnostics")
            for version in range(2, 6):
                start = time.perf_counter()
                client.send_notification("textDocument/didChange", {
                    "textDocument": dict(doc, version=version),
                    "contentChanges": [{"text": MAIN + f"// {version}\n"}]})
                msg = client.notification("textDocument/publishDiagnostics")
                edits.append((time.perf_counter() - start) * 1000)
                if msg["params"]["version"] != version or msg["params"]["diagnostics"]:
                    raise RuntimeError(msg)
                for _ in range(3):
                    start = time.perf_counter()
                    result = client.request("textDocument/hover", params)
                    hovers.append((time.perf_counter() - start) * 1000)
                    if not result.get("result"):
                        raise RuntimeError(result)
                for method in ("definition", "documentSymbol"):
                    if not client.request("textDocument/" + method, params).get("result"):
                        raise RuntimeError(method)
            live = resident_kib(client.process)
            client.send_notification("textDocument/didClose", {"textDocument": doc})
            client.notification("textDocument/publishDiagnostics")
            client.request("shutdown")
            closed = resident_kib(client.process)
            client.send_notification("exit")
            if client.wait_exit():
                raise RuntimeError(client.stderr)
        finally:
            client.close()
        calls = client.stderr.count("meo lsp: analysis call")
        print(f"calls={calls} diagnostics={statistics.median(edits):.3f}ms "
              f"hover={statistics.median(hovers):.3f}ms RSS KiB open={live} closed={closed}")
        if calls != (25 if args.baseline else 5):
            raise RuntimeError(client.stderr)

        if not args.baseline:
            expression_diagnostics(exe, root, doc)
            exercise(exe, root, doc, params)
            if args.fail_key:
                checkpoints(exe, root, doc, params)
                for key in ("MEO_LSP_FAIL_KEY", "MEO_LSP_FAIL_CAPTURE"):
                    os.environ[key] = "1"
                    try:
                        exercise(exe, root, doc, params, True)
                    finally:
                        del os.environ[key]
            print("PASS LSP reuse and cancellation")


if __name__ == "__main__":
    main()
