"""Phase 23 real projects, diagnostics and lifetime checks."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import subprocess
import tempfile

from tests.stdlib.utilities.codec_tests import HERE, command, allocations, require
from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.lsp.lsp_protocol_tests import test_uri

FIX = HERE / "stdlib/packages/library_projects"


def run_both(compiler, app, expected):
    command(app, compiler, "check")
    command(app, compiler, "build")
    require(command(app, compiler, "run") == expected, "release output")
    command(app, compiler, "build", "--debug")
    require(command(app, app / "build/debug" / (app.name + compiler.suffix)) == expected, "debug output")


def lab(compiler, root):
    command(root, compiler, "create", "cli", "lab")
    app = root / "lab"
    with (app / "meo.toml").open("a") as file:
        file.write('\n[native]\nsource="lab.h"\nheaders=["types.h"]\nunits=["sqlite.c"]\n')
    (app / "types.h").write_bytes((FIX / "types.h").read_bytes())
    (app / "sqlite.c").write_bytes(b"#define PHASE23_QUERY\n" + (HERE / "interop/providers/native/native_sqlite_lifetime.c").read_bytes())
    for name, dst in (("lab.h", "lab.h"), ("lab.meo", "src/lab/main.meo")):
        (app / dst).write_bytes((FIX / name).read_text(encoding="utf-8-sig").encode())
    run_both(compiler, app, b"lab-ok")
    print("PASS offline HTTP, SQLite and float32 matrix", flush=True)


def native_allocations(compiler, root, sanitize):
    # Use the same sources as the project. Include both adapters under the
    # allocation probe so native and managed allocations share its ledger.
    header = root / "adapter.h"
    header.write_bytes((FIX / "types.h").read_bytes())
    (root / "api.c").write_bytes((FIX / "lab.h").read_bytes() + b'\n#define PHASE23_QUERY\n#include "native_sqlite_lifetime.c"\n')
    (root / "native_sqlite_lifetime.c").write_bytes((HERE / "interop/providers/native/native_sqlite_lifetime.c").read_bytes())
    source = root / "native.meo"
    source.write_bytes((FIX / "lab.meo").read_bytes().replace(b"module lab;", b"", 1))
    allocations(compiler, root, sanitize, source, "Phase 23 native", b"lab-ok", headers=[header], flags=["-DMEO_EXAMPLE_NATIVE_PROBE"])


def abi(compiler, root):
    app = root / "exports"
    folder = app / "src/exports"
    folder.mkdir(parents=True)
    (app / "meo.toml").write_text("[package]\nname='exports'\nkind='library'\n")
    src = (HERE / "interop/abi/abi_v2/exports.meo").read_text(encoding="utf8")
    headers = []
    for number in ("42", "0x2_a", "0o5_2", "0O52"):
        (folder / "lib.meo").write_text(src + '\nexport "C" int64 answer() { return ' + number + '; }\n')
        bundle = Path(command(app, compiler, "build").decode())
        headers.append((bundle / "exports.h").read_bytes())
    require(len(set(headers)) == 1 and b"answer" in headers[0], "ABI header mismatch")
    print("PASS ABI v2 export fixture with equivalent literal spellings", flush=True)


def projects(compiler, root):
    command(root, compiler, "create", "cli", "usage")
    app = root / "usage"
    path = app / "src/usage/main.meo"
    prefix = "module usage;\n"
    good = prefix + (FIX / "values.meo").read_text(encoding="utf-8-sig")
    path.write_bytes(good.encode())
    run_both(compiler, app, b"wave-ok")
    saved = (app / "build" / ("usage" + compiler.suffix)).read_bytes()
    formatted = command(app, compiler, "fmt", path)
    for token in (b"0b1010_0101", b"0XFFFF_FFFF_FFFF_FFFF", b"1_2.5_0e+0_1", b"0_012", b"0o1_6"):
        require(token in formatted, token)
    cases = [
        ("T twice<T : numeric>(T xValue) { return xValue + xValue; }\nvoid main() {\n string s = twice(\"x\");\n}", "got string at 'twice'", "twice"),
        ("class Box { int64 xValue; }\nvoid main() {\n weak Box itemView;\n int64 iValue = itemView.xValue;\n}", "can expire", "xValue"),
        ("class Box {}\nvoid main() {\n own Box aOwner = new Box();\n aOwner = new Box();\n}", "cannot reassign strong owner", "aOwner"),
        ("class Box {}\nBox give() { own Box itemOwner = new Box(); return itemOwner; }\nvoid main() {}", "cannot be returned by value", "give"),
        ("class Box {}\nvoid main() {\n own List<embed Box> items = new List<embed Box>();\n items[0] = new Box();\n}", "embedded list elements cannot be assigned", "items"),
        ("class Box { int64 xValue; }\nalias Read = int64 Function();\nvoid main() {\n own Box xOwner = new Box();\n own Read callOwner = () { return xOwner.xValue; };\n}", "closure cannot capture strong owner", "xOwner"),
    ]
    for literal, hint in (("0x", "digit"), ("0b12", "base-2"), ("0o78", "base-8"),
                          ("0O_7", "digit"), ("0o400", "uint8"), ("1__0", "separator"),
                          ("12_", "separator"), ("0x_1", "digit"), ("1.2_e3", "separator"),
                          ("1e_9", "exponent"), ("0x10000000000000000", "uint64"),
                          ("0x100", "uint8")):
        cases.append(("void main() {\n uint8 xValue = " + literal + ";\n}", hint, literal))
    uri = test_uri(path)
    client = LspClient([compiler, "lsp", "--stdio"], cwd=app)
    try:
        client.request("initialize", {"rootUri": test_uri(app), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "meo", "version": 1, "text": good}})
        def diagnostics(version):
            return client.notification("textDocument/publishDiagnostics", lambda m:
                m["params"]["uri"] == uri and m["params"]["version"] == version)["params"]["diagnostics"]
        require(not diagnostics(1), "valid editor program")
        for version, (source, expected, token) in enumerate(cases, 2):
            body = prefix + source + "\n"
            line = body[:body.rindex(token)].count("\n")
            path.write_bytes(body.encode())
            client.send_notification("textDocument/didChange", {"textDocument": {
                "uri": uri, "version": version}, "contentChanges": [{"text": body}]})
            items = diagnostics(version)
            require(items and expected in items[0]["message"] and
                    items[0]["range"]["start"]["line"] == line, (source, items))
            for action in ("check", "build"):
                p = subprocess.run([compiler, action], cwd=app, capture_output=True, timeout=60)
                require(p.returncode and expected.encode() in p.stderr and
                        f"main.meo:{line+1}:".encode() in p.stderr, (source, p.stderr))
                require((app / "build" / ("usage" + compiler.suffix)).read_bytes() == saved, "rollback")
        client.request("shutdown")
        client.send_notification("exit", {})
        require(client.wait_exit() == 0, "shutdown")
    finally:
        client.close()
    print("PASS project, formatting, CLI/LSP and rollback", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        compiler = args.compiler.resolve()
        abi(compiler, root)
        projects(compiler, root)
        lab(compiler, root)
        native_allocations(compiler, root, args.sanitize)
        allocations(compiler, root, args.sanitize, FIX / "values.meo", "Phase 23")
