"""Render public declarations from a checked Meo module using its language server."""
import argparse
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tests/harness"))
from lsp_client import LspClient


def render(compiler, root, source):
    text = source.read_bytes().decode("utf-8-sig")
    uri = source.as_uri()
    client = LspClient([str(compiler), "lsp", "--stdio"], cwd=root)
    try:
        def request(method, params):
            reply = client.request(method, params)
            if "error" in reply:
                raise ValueError((params, reply["error"]))
            return reply["result"]

        request("initialize", {"processId": None, "rootUri": root.as_uri(), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "meo", "version": 1, "text": text}})
        diagnostics = client.notification("textDocument/publishDiagnostics",
            lambda m: m["params"]["uri"] == uri)["params"]["diagnostics"]
        for item in diagnostics:
            if item.get("severity", 1) == 1:
                raise ValueError(f"{source}:{item['range']['start']['line']+1}: {item['message']}")
        doc = {"textDocument": {"uri": uri}}
        symbols = request("textDocument/documentSymbol", doc)
        lines = text.splitlines()
        # Uninstantiated templates can be absent from documentSymbol.
        known = {(s["name"], s["location"]["range"]["start"]["line"]) for s in symbols}
        masked = re.sub(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\x60.*?\x60',
                        lambda m: re.sub(r"[^\n]", " ", m.group()), text, flags=re.S)
        for i, line in enumerate(masked.splitlines()):
            match = re.match(r"^\s*public\s+(?:struct|class|interface|[\w.?<>]+)\s+(\w+)\s*<", line)
            if match and (match[1], i) not in known:
                pos = {"line": i, "character": len(line[:match.start(1)].encode("utf-16-le")) // 2}
                symbols.append({"name": match[1], "kind": 12, "location": {
                    "uri": uri, "range": {"start": pos}}})
        entries = {}
        for symbol in symbols:
            loc = symbol["location"]
            if loc["uri"] != uri or symbol["kind"] in (8, 13, 22):
                continue
            pos = loc["range"]["start"]
            i = pos["line"]
            name = symbol["name"]
            if not lines[i].lstrip().startswith("public "):
                continue
            signature = re.split(r"[{;]", "\n".join(lines[i:]), maxsplit=1)[0].strip()
            if not re.search(r"(?<!\w)" + re.escape(name) + r"(?!\w)", signature):
                continue
            hover = request("textDocument/hover", {**doc, "position": pos})
            detail = hover["contents"]["value"] if hover else ""
            notes = []
            while i and lines[i-1].strip().startswith("///"):
                i -= 1
                notes.insert(0, lines[i].strip()[3:].strip())
            entries.setdefault(name, []).append((signature, detail, notes))
        output = ["# " + source.relative_to(root).as_posix()]
        for name, declarations in entries.items():
            output.append("## " + name)
            for signature, detail, notes in declarations:
                output.append("~~~meo\n" + signature + "\n~~~")
                if detail:
                    output.append(detail)
                for note in notes:
                    if note.startswith("See: "):
                        ref = note[5:].strip()
                        if ref not in entries:
                            raise ValueError(f"{source}: unresolved reference {ref}")
                        note = f"See [{ref}](#{ref.lower()})"
                    output.append(note)
        request("shutdown", None)
        client.send_notification("exit")
        if client.wait_exit() != 0:
            raise ValueError(client.stderr)
        return "\n\n".join(output)
    finally:
        client.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("source", type=Path)
    args = parser.parse_args()
    print(render(args.compiler.resolve(), Path.cwd().resolve(), args.source.resolve()))
