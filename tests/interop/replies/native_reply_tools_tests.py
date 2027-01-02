"""Check a scoped handler at source level, including two independent pauses."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import tempfile

from tests.tooling.debugger.debug_engine_probe import Dap
from tests.tooling.debugger.debug_stepping_tests import INITIALIZE
from tests.tooling.lsp.lsp_feature_tests import LspClient, position, test_uri
from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_generation_tests import put, run

SOURCE = """module policy;
import std.console { print };
alias Compare = int64 Function(int64);
extern "C" int64 testPolicy(int64 seedValue, c_reply<(int64), int64> limits(64, 8) handlerValue);

void main() {
    int64 offsetValue = 1;
    own Compare policy = (int64 nValue) {
        int64 answerValue = nValue + offsetValue;
        return answerValue;
    };
    unsafe {
        print(testPolicy(40, policy));
    }
}
"""
BRIDGE = """#include <stdint.h>
int64_t testPolicy(int64_t seed, int (*fn)(uint64_t, int64_t, int64_t *), uint64_t ticket) {
    int64_t first, second;
    if (fn(ticket, seed, &first) || fn(ticket, first, &second)) return -1;
    return second;
}
"""


def editor(compiler, app, path):
    client = LspClient([compiler, "lsp", "--stdio"], cwd=app)
    doc = dict(uri=test_uri(path))
    try:
        client.request("initialize", {"rootUri": test_uri(app), "capabilities": {}})
        client.send_notification("initialized", {})
        for version, source in enumerate([SOURCE, SOURCE.replace("64, 8", "64, 0"), SOURCE], 1):
            if version == 1:
                client.send_notification("textDocument/didOpen", {"textDocument":
                    dict(doc, languageId="meo", text=source, version=version)})
            else:
                client.send_notification("textDocument/didChange", {"textDocument":
                    dict(doc, version=version), "contentChanges": [{"text": source}]})
            errors = client.notification("textDocument/publishDiagnostics",
                lambda m: m["params"]["uri"] == doc["uri"] and m["params"]["version"] == version)
            diagnostics = errors["params"]["diagnostics"]
            if version == 2:
                require(diagnostics and "positive integer" in diagnostics[0]["message"], diagnostics)
            else:
                require(not diagnostics, diagnostics)

        def query(method, where):
            return client.request("textDocument/" + method, dict(textDocument=doc, position=where))["result"]

        at = position(SOURCE, "policy))", 2)
        location = query("definition", at)
        require(location and location["range"]["start"] == position(SOURCE, "policy ="), location)
        hover = query("hover", at)
        require(hover and "policy" in hover["contents"]["value"], hover)
        help_ = query("signatureHelp", position(SOURCE, "40, policy", 4))
        require(help_ and "c_reply<(int64), int64> limits(64, 8)" in help_["signatures"][0]["label"], help_)
        print("PASS editor", help_["signatures"][0]["label"], flush=True)
        client.send_notification("textDocument/didClose", {"textDocument": doc})
        client.request("shutdown")
        client.send_notification("exit")
        require(client.wait_exit() == 0, client.stderr)
    finally:
        client.close()


def debugger(compiler, app, path):
    line = position(SOURCE, "return answerValue;")["line"] + 1
    dap = Dap([str(compiler), "debug", "--dap"], app, app.parent / "dap.log")
    try:
        def command(name, args):
            answer = dap.response(dap.send(name, args))
            require(answer["success"], answer)
            return answer.get("body", {})
        command("initialize", INITIALIZE)
        launch = dap.send("launch", {})
        dap.event("initialized")
        points = command("setBreakpoints", {"source": {"path": str(path)}, "breakpoints": [{"line": line}]})
        require(points["breakpoints"][0]["verified"], points)
        command("configurationDone", {})
        require(dap.response(launch)["success"], "launch failed")
        stale = None
        for i in range(2):
            thread = dap.event("stopped")["body"]["threadId"]
            frame = command("stackTrace", {"threadId": thread, "levels": 8})["stackFrames"][0]
            require(frame["line"] == line and Path(frame["source"]["path"]).samefile(path), frame)
            if stale:
                result = dap.response(dap.send("variables", dict(variablesReference=stale)))
                require(not result["success"] or not result.get("body", {}).get("variables"), result)
            scopes = command("scopes", dict(frameId=frame["id"]))["scopes"]
            stale = next(s["variablesReference"] for s in scopes if s["name"] == "Locals")
            values = command("variables", dict(variablesReference=stale))["variables"]
            require(any(v["name"] == "answerValue" and str(41+i) in v["value"] for v in values), values)
            command("continue", {"threadId": thread})
        dap.event("terminated")
        print("PASS two callback pauses, values, invalidation and resume")
    finally:
        dap.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--dap", action="store_true")
    args = parser.parse_args()
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="policy tools ") as folder:
        root = Path(folder).resolve()
        run(compiler, "create", "cli", "policy", cwd=root)
        app = root / "policy"
        path = app / "src/policy/main.meo"
        with (app / "meo.toml").open("a") as f:
            f.write('\n[native]\nsource="bridge.h"\n')
        put(app / "bridge.h", BRIDGE)
        put(path, SOURCE)
        run(compiler, "check", cwd=app)
        run(compiler, "build", cwd=app)
        require(run(compiler, "run", cwd=app) == "42", "wrong policy answer")
        editor(compiler, app, path)
        if args.dap:
            debugger(compiler, app, path)
