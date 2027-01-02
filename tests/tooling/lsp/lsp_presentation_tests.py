"""Exercise shared formatting, tokens, hints and checked import edits."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import subprocess
import sys
import tempfile

from tests.tooling.lsp.lsp_feature_tests import LspClient, position, test_uri

ROOT = TESTS.parent
SOURCE = """module pretty;
import std.console { print };
void main() {
    // Unicode ☃ and { in comments
    /* comment
       } keep indentation */
    int64 café = (0O2_5 << 1) & 0xFF;
    string textValue2 = `first
   second {x}`;
    print(`🌍 ${café}`);
    /* \U0001f30d */ if (café == 42) {
        print(textValue2);
    }
}""".replace("\n", "\r\n")
MESSY = SOURCE.replace("    int64", "\tint64").replace("        print(textValue2);", "print(textValue2);   ")


def probe(cc, root, flags):
    if sys.platform == "darwin":
        # The POSIX path adapter uses the same iconv routines as the driver.
        flags = [*flags, "-liconv"]
    if os.name == "nt":
        dist = cc.parents[2]
        flags = ["--no-default-config", "--target=x86_64-w64-windows-gnu",
                 f"--sysroot={dist / 'mingw'}", f"--ld-path={dist / 'llvm/bin/ld.lld.exe'}",
                 "-rtlib=libgcc", "-static", *flags]
    exe = root / "probe.exe"
    subprocess.run([cc, *flags, "-std=c99", "-I", ROOT / "compiler/include", "-I", ROOT / "third_party/tomlc17",
                    ROOT / "driver/lsp/lsp_presentation.c", ROOT / "driver/lsp/lsp_documents.c",
                    ROOT / "driver/common/json.c", ROOT / "tests/language/expressions/providers/format_probe.c", "-o", exe], cwd=root, check=True)
    subprocess.run([exe, (root / "probe.meo").as_uri()], cwd=root, check=True)
    assert not list(root.glob("original.meo.fmt.*"))


def exercise(exe, root):
    subprocess.run([exe, "create", "cli", "pretty"], cwd=root, check=True)
    project = root / "pretty"
    path = project / "src/pretty/main.meo"

    def cli(*args, status=0):
        r = subprocess.run([exe, *args], cwd=project, capture_output=True)
        assert r.returncode == status, (args, r.returncode, r.stderr)
        return r.stdout

    path.write_bytes(MESSY.encode())
    cli("build")
    before = cli("run")
    cli("fmt", "--check", path, status=1)
    assert cli("fmt", path) == SOURCE.encode()
    assert path.read_bytes() == MESSY.encode()
    cli("fmt", "--write", path)
    assert path.read_bytes() == SOURCE.encode()
    stamp = path.stat().st_mtime_ns
    cli("fmt", "--write", path)
    cli("fmt", "--check", path)
    assert path.stat().st_mtime_ns == stamp and cli("run") == before and b"42" in before
    cli("fmt", "--bad", path, status=2)
    for bad in (MESSY[:-1], MESSY + "/*", MESSY + "\x00"):
        path.write_bytes(bad.encode())
        cli("fmt", "--write", path, status=1)
        assert path.read_bytes() == bad.encode()
    path.write_bytes(SOURCE.encode())
    for name in ("one", "two"):
        folder = project / "src" / name
        folder.mkdir()
        (folder / "lib.meo").write_text(f"module {name}; public void both() {{}}" +
            (" public void unique() {}" if name == "one" else ""), encoding="utf8")
    client = LspClient([exe, "lsp", "--stdio"], cwd=project)
    uri = test_uri(path)
    doc = {"uri": uri, "version": 1}

    def request(method, **params):
        return client.request("textDocument/" + method, dict(textDocument=doc, **params))

    def update(text):
        if doc["version"] == 1 and text == MESSY:
            client.send_notification("textDocument/didOpen", {
                "textDocument": dict(doc, text=text, languageId="meo")})
        else:
            doc["version"] += 1
            client.send_notification("textDocument/didChange", {
                "textDocument": doc, "contentChanges": [{"text": text}]})
        return client.notification("textDocument/publishDiagnostics", lambda m:
            m["params"]["uri"] == uri and m["params"]["version"] == doc["version"])["params"]["diagnostics"]

    def tokens(source):
        rows = source.splitlines()
        symbols = []
        data = request("semanticTokens/full")["result"]["data"]
        spans = []
        line = column = 0
        for i in range(0, len(data), 5):
            dy, dx, width, kind, flags = data[i:i+5]
            line += dy
            column = dx if dy else column + dx
            assert not spans or (line, column) >= (spans[-1][0], spans[-1][1]+spans[-1][2])
            spans.append((line, column, width, legend[kind], flags))
            row = rows[line].encode("utf-16-le")
            symbols.append((row[column*2:(column+width)*2].decode("utf-16-le"), kind, flags))
        return spans, symbols

    try:
        caps = client.request("initialize", {"rootUri": test_uri(project), "capabilities": {}})["result"]["capabilities"]
        legend = caps["semanticTokensProvider"]["legend"]["tokenTypes"]
        client.send_notification("initialized", {})
        assert not update(MESSY)
        _, original = tokens(MESSY)
        edits = request("formatting", options={})["result"]
        assert len(edits) == 1 and edits[0]["newText"] == SOURCE
        assert not update(SOURCE)
        assert request("formatting", options={})["result"] == []
        spans, resolved = tokens(SOURCE)
        assert resolved == original
        at = position(SOURCE, "if (café", 4)
        assert (at["line"], at["character"], len("café"), "variable", 0) in spans, spans
        whole = {"start": {"line": 0, "character": 0}, "end": {"line": len(SOURCE.splitlines())-1, "character": 1}}
        hints = request("inlayHint", range=whole)["result"]
        assert any(item["label"] == ": int64" for item in hints), hints
        for name, module in (("print", "std.console"), ("both", None),
                             ("unique", "one"), ("unknown", None)):
            args = "42" if name == "print" else ""
            text = "module pretty;\r\nvoid main() { " + name + "(" + args + "); }\r\n"
            ds = update(text)
            assert ds and ds[0]["code"] == 2771956789, ds
            assert request("semanticTokens/full")["result"]["data"] == []
            assert "error" in request("formatting", options={})
            params = dict(range=ds[0]["range"], context={"diagnostics": ds})
            items = request("codeAction", **params)["result"]
            stale = client.request("textDocument/codeAction", dict(params,
                textDocument=dict(doc, version=doc["version"]-1)))
            assert stale["error"]["code"] == -32801
            if not module:
                assert not items, items
                continue
            assert len(items) == 1, (name, items)
            change = items[0]["edit"]["documentChanges"][0]
            assert change["textDocument"] == doc
            insertion = change["edits"][0]["newText"]
            assert insertion == "import " + module + " { " + name + " };\r\n"
            assert not update(text.replace("\r\n", "\r\n"+insertion, 1))
        assert path.read_bytes() == SOURCE.encode()
        client.request("shutdown")
        client.send_notification("exit")
        assert client.wait_exit() == 0
    finally:
        client.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--cc-arg", action="append", default=[])
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="meo-fmt-") as folder:
        probe(args.cc.resolve(), Path(folder), args.cc_arg)
        exercise(args.compiler.resolve(), Path(folder))
    print("PASS semantic tokens, hints, import checks and source formatting")
