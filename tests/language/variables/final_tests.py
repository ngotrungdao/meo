"""Single assignment through the real project and editor paths."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import tempfile
import re
import subprocess
import time
from types import SimpleNamespace
from tests.support.allocations import audit_compiler_cleanup
from tests.interop.events.native_event_queue_tests import compile_probe
from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.lsp.lsp_feature_tests import test_uri, position
from tests.interop.replies.native_advanced_reply_tests import rejected
from tests.interop.bindings.native_author_tests import require
from tests.interop.bindings.native_generation_tests import put, run

PROGRAM = """module finals;
import std.console { print };
public final int64 baseValueValue = four * 10;
final int64 four = 4;
final string expectedValue = "Meo";
final bool enabled = (four == 4) && true;
final float64 half = 1.0 / 2.0;
class Player {
    public static final int64 baseValue = baseValueValue;
    final string nameValue = "Meo";
    final int64 idValue;
    constructor(int64 idValue) {
        if (idValue > 0) { this.idValue = idValue; }
        else { this.idValue = 2; }
    }
}
int64 finalExample(int64 argValue) { return argValue; }
int64 read(final int64 argValue) { return argValue; }
void main() {
    final int64 nValue = read(2);
    final int64 pointValue = nValue;
    int64 copyValue = pointValue;
    copyValue = copyValue + 1;
    own Player player = new Player(pointValue);
    if (enabled && half == 0.5 && player.nameValue == expectedValue && copyValue == 3) {
        print(finalExample(Player.baseValue + player.idValue));
    }
}
"""


# Equivalent mutable program, compiled by the same toolchain on each host.
CONTROL = (PROGRAM[:PROGRAM.index("public final")] + PROGRAM[PROGRAM.index("class Player"):])
CONTROL = (CONTROL.replace("public static", "static").replace("baseValue = baseValueValue", "baseValue = 40")
           .replace('string nameValue = "Meo";', 'string nameValue;')
           .replace('if (idValue > 0)', 'this.nameValue = "Meo"; if (idValue > 0)')
           .replace('enabled && half == 0.5 && player.nameValue == expectedValue',
                    'true && 0.5 == 0.5 && player.nameValue == "Meo"')
           .replace("final ", ""))


EXTRA = """module finals;
import std.console { print };
enum Mode : uint8 { Red = 1, Blue = 2 }
flags Access { Read = 1, Write = 2 }
final Mode modeValue = Mode.Red;
final Access both = Access.Read | Access.Write;
final string textValue2 = "ready";
final int64 codeValue = 42;
final bool shortValue = true || (1 / 0 == 0);
final int8 min = -128;
final float32 ratio = 3.0 / 2.0;
final int64 converted = ratio.toInt64();
final uint64 unsignedValue = 18446744073709551615;
class Base {
    final int64 numberValue;
    constructor(int64 nValue) { this.numberValue = nValue; }
}
class Child extends Base {
    final string textValue2;
    constructor(string textValue2) { super(42); this.textValue2 = textValue2; }
}
T identity<T : value>(final T itemValue) { return itemValue; }
int64 finalExample() { return 42; }
void main() {
    final int64 resolved = "5".parseInt64();
    final string dataValue = textValue2;
    string changedValue = dataValue;
    changedValue = "changed";
    own Child sourceOwner = new Child(dataValue);
    weak Child sourceView = &sourceOwner;
    own Child copyOwner = new Child.copy(sourceView) ?? new Child("");
    if (modeValue == Mode.Red && both.has(Access.Read) && shortValue &&
        converted == 1 && resolved == 5 && min == -128 && ratio == 1.5 &&
        copyOwner.textValue2 == "ready" && identity(copyOwner.numberValue) == finalExample()) {
        print(codeValue);
    }
}
"""


LIFETIME = """module finals;
import std.console { print };
exception Stop {}
alias Reader = int64 Function();
class Ticket {
    final string textValue2;
    final int64 idValue;
    constructor(int64 nValue) {
        this.textValue2 = "id:" + nValue.toString();
        if (nValue == 1) { throw Stop(); }
        this.idValue = nValue;
    }
}
void main() {
    try { own Ticket badOwner = new Ticket(1); }
    catch (Stop errorValue) {}
    own Ticket ticket = new Ticket(42);
    final int64 idValue = ticket.idValue;
    own Reader readOwner = () { return idValue; };
    {
        own Task<void> workOwner = async {
            final string holdValue = "hold" + idValue.toString();
            yield();
            yield();
        };
        yield();
    }
    yield();
    if (ticket.textValue2 == "id:42") { print(readOwner()); }
}
"""


STORAGE = """module finals;
import std.console { print };
final int64 answerValue = 42;
class State {
    static int64 localValue = answerValue;
    static final int64 firstValue = State.localValue;
    final int64 numberValue = answerValue;
}
class Key { final string caption = "key"; }
void main() {
    State.localValue = 7;
    final int64 here = State.firstValue;
    own Isolate<int64> childOwner = isolate { return State.firstValue; };
    own Map<embed Key, weak State> map = new Map<embed Key, weak State>();
    weak Key keyView = null;
    {
        own State targetOwner = new State();
        weak State target = &targetOwner;
        map.insert(new Key(), target);
        for (weak Key itemView in map) { keyView = itemView; }
        if (keyView == null) { return; }
    }
    final int64 there = await childOwner;
    if (keyView == null && map.isEmpty() && here == 7 && there == answerValue) {
        print(there);
    }
}
"""


def allocations(compiler, root, program=PROGRAM):
    raw = root / "raw.meo"
    put(raw, program.split("\n", 1)[1])
    c = root / "program.c"
    start = time.monotonic()
    run(compiler, "--emit-c", raw, c, cwd=root)
    emission = time.monotonic() - start
    emitted = c.read_bytes()
    run(compiler, "--emit-c", raw, c, cwd=root)
    require(emitted == c.read_bytes(), "non-deterministic C")
    start = time.monotonic()
    probe, env = compile_probe(SimpleNamespace(compiler=compiler, root=root), "probe",
        TESTS / "memory/allocations/providers/allocation_probe.c", root, args.sanitize,
        "-DMEO_RUNTIME_VALIDATE", "-DMEO_REPORT_LIVE_BYTES", "-DMEO_COUNT_ATTEMPTS")
    build = time.monotonic() - start

    def execute(*params):
        result = subprocess.run([probe, *params], cwd=root, env=env, text=True, capture_output=True, timeout=25)
        require(re.search(r"final 0\s*$", result.stderr, re.M) and "Sanitizer" not in result.stderr, result)
        return result

    start = time.monotonic()
    good = execute("count")
    require(good.returncode == 0 and good.stdout.strip() == "42", good)
    count = int(re.search(r"allocation attempts (\d+)", good.stderr)[1])
    print("PASS emit/build/run ms", [round(t*1000, 2) for t in (emission, build, time.monotonic()-start)],
          "C bytes", c.stat().st_size, "exe", probe.stat().st_size, good.stderr, flush=True)
    require(count > 0, count)
    for i in range(1, count+1):
        for mode in ("once", "repeat"):
            failure = execute(str(i), mode)
            # A detached task reports its own OOM without failing its parent.
            child_failure = (program == LIFETIME and failure.returncode == 0 and
                             failure.stdout.strip() == "42" and
                             "unobserved task exception 'OutOfMemoryException'" in failure.stderr)
            require(child_failure or (failure.returncode == 1 and
                    ("MEO " in failure.stderr or "OutOfMemoryException" in failure.stderr)), failure)
    print("PASS allocation denial", count, flush=True)


def editor(compiler, app, src):
    client = LspClient([compiler, "lsp", "--stdio"], cwd=app)
    uri = test_uri(src)
    try:
        client.request("initialize", {"rootUri": test_uri(app), "capabilities": {}})
        client.send_notification("initialized", {})
        client.send_notification("textDocument/didOpen", {"textDocument": dict(
            uri=uri, version=1, languageId="meo", text=PROGRAM)})
        for version in (1, 2, 3):
            if version > 1:
                text = PROGRAM.replace("four = 4;", "four = 1 / 0;") if version == 2 else PROGRAM
                client.send_notification("textDocument/didChange", {"textDocument": dict(uri=uri, version=version),
                                         "contentChanges": [{"text": text}]})
            diagnostics = client.notification("textDocument/publishDiagnostics",
                lambda m: m["params"]["uri"] == uri)["params"]["diagnostics"]
            require(bool(diagnostics) == (version == 2), diagnostics)
        for name in ("four", "pointValue", "argValue"):
            request = dict(textDocument={"uri": uri}, position=position(PROGRAM, name, 1))
            definition = client.request("textDocument/definition", request)
            require(definition.get("result", {}).get("uri") == uri, definition)
            hover = client.request("textDocument/hover", request)
            require("final " in str(hover), hover)
            if name == "four":
                require("four = 4" in str(hover), hover)
            refs = client.request("textDocument/references", dict(request, context={"includeDeclaration": True}))
            require(len(refs["result"]) >= 2, refs)
            result = client.request("textDocument/rename", dict(request, newName="renamed"))
            require(str(result).count("renamed") >= 2, result)
        completion = client.request("textDocument/completion", dict(
            textDocument={"uri": uri}, position=position(PROGRAM, "int64 copyValue = pointValue", len("int64 copyValue = p"))))
        require(any(i["label"] == "pointValue" for i in completion["result"]["items"]), completion)
        client.request("shutdown")
        client.send_notification("exit")
        require(client.wait_exit() == 0, client.stderr)
    finally:
        client.close()
    print("PASS editor recovery, hover and rename")


def packages(compiler, root, app, src):
    pkg = root / "sizes"
    (pkg / "src/sizes").mkdir(parents=True)
    put(pkg / "meo.toml", '[package]\nname="sizes"\nkind="library"\n')
    put(pkg / "src/sizes/units.meo", "module sizes;\npublic final int64 kib = 1024;\n")
    put(pkg / "src/sizes/values.meo",
        "module sizes;\nfinal int64 hidden = 42;\npublic final int64 mib = kib * kib;\n")
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[dependencies]\nsizes={path="../sizes"}\n')
    for declaration, name in [("import sizes as sz;", "sz.mib"), ("import sizes { mib };", "mib")]:
        code = "module finals;\nimport std.console { print };\n" + declaration + "\nvoid main() { print(" + name + "); }\n"
        put(src, code)
        require(run(compiler, "run", cwd=app) == "1048576", "module import")
        run(compiler, "update", cwd=app)
        run(compiler, "build", "--locked", cwd=app)
    client = LspClient([compiler, "lsp", "--stdio"], cwd=app)
    try:
        client.request("initialize", {"rootUri": test_uri(app), "capabilities": {}})
        client.send_notification("initialized", {})
        uri = test_uri(src)
        client.send_notification("textDocument/didOpen", {"textDocument": dict(
            uri=uri, version=1, languageId="meo", text=code)})
        response = client.request("textDocument/definition", dict(
            textDocument={"uri": uri}, position=position(code, "print(mib", 7)))
        require("values.meo" in str(response), response)
        client.request("shutdown")
        client.send_notification("exit")
        require(client.wait_exit() == 0, client.stderr)
    finally:
        client.close()
    print("PASS public finals, aliases, selective imports and locked build")
    library_rollback(compiler, pkg)


def library_rollback(compiler, pkg):
    api = pkg / "src/sizes/api.meo"
    good = 'module sizes;\nexport "C" int64 good() { final int64 nValue = 42; return nValue; }\n'
    put(api, good)
    run(compiler, "build", cwd=pkg)

    def published():
        return {p.relative_to(pkg): p.read_bytes() for p in (pkg / "build").rglob("*") if p.is_file()}

    previous = published()
    require(previous, "missing published library")
    put(api, good.replace("return nValue;", "nValue = 3; return nValue;"))
    failure = subprocess.run([compiler, "build"], cwd=pkg, capture_output=True, text=True, timeout=60)
    require(failure.returncode and "api.meo:2" in failure.stderr and "final" in failure.stderr, failure)
    require(previous == published(), "failed build changed a library bundle")
    put(api, good)
    run(compiler, "build", cwd=pkg)
    print("PASS library rollback and repair")


def static_failure(compiler, app, src):
    put(src, """module finals;
import std.console { print };
exception Stop {}
class State {
    static int64 attempts = 0;
    static final string nameValue = load();
}
string load() {
    State.attempts = State.attempts + 1;
    final string localValue = "allocated" + State.attempts.toString();
    throw Stop();
}
void main() {
    try { print(State.nameValue); } catch (Stop stopValue) {}
    try { print(State.nameValue); } catch (InitializationException failedValue) {
        print(State.attempts);
    }
}
""")
    require(run(compiler, "run", cwd=app) == "1", "failed static initialization retried")
    print("PASS failed final static initialization")


def profiles(compiler, app, src):
    for source in (CONTROL, EXTRA):
        put(src, source)
        require(run(compiler, "run", cwd=app) == "42", "release control")
        run(compiler, "build", "--debug", cwd=app)
        require(run(app / "build/debug" / ("finals" + compiler.suffix), cwd=app) == "42", "debug control")
    print("PASS mutable and folded results in both profiles")


def verify(compiler, root):
    run(compiler, "create", "cli", "finals", cwd=root)
    app = root / "finals"
    src = app / "src/finals/main.meo"
    put(src, PROGRAM)
    run(compiler, "check", cwd=app)
    require(run(compiler, "run", cwd=app) == "42", "release")
    run(compiler, "build", "--debug", cwd=app)
    require(run(app / "build/debug" / ("finals" + compiler.suffix), cwd=app) == "42", "debug")
    for before, after, message in [
        ("int64 finalExample(", "int64 final(", "expected an identifier"),
        ("int64 finalExample(", "int64 try(", "expected an identifier"),
        ("int64 finalExample(", "int64 own(", "expected an identifier"),
        ("{ print };", "{ print, };", "trailing comma"),
        ("read(2)", "read(2, /* comment */ )", "trailing comma"),
        ("final int64 argValue)", "final int64 argValue,)", "trailing comma"),
        ("final int64 nValue", "final final int64 nValue", "expected an identifier"),
        ("own Player player =", "final own Player player =", "final"),
        ("four = 4;", "four = read(4);", "compile-time"),
        ("four = 4;", "four = baseValueValue;", "baseValueValue -> four -> baseValueValue"),
        ("four = 4;", "four = 1 / 0;", "division by zero"),
        ("four = 4;", "four = 9223372036854775807 + 1;", "overflow"),
        ("read(2);", "read(2); nValue = 3;", "final"),
        ("read(final int64 argValue) {", "read(final int64 argValue) { argValue = 2;", "final"),
        ("if (enabled", "player.idValue = 3; if (enabled", "final"),
        ("copyValue = copyValue + 1;", "pointValue = 3;", "final"),
        ("baseValue = baseValueValue;", "baseValue = Player.baseValue + 1;", "circular static"),
        ("copyValue = copyValue + 1;", "Player.baseValue = 3;", "final"),
        ("else { this.idValue = 2; }", "", "must initialize"),
        ("this.idValue = 2;", "this.idValue = 2; this.idValue = 3;", "reinitialize"),
        ("this.idValue = 2;", "this.idValue = this.idValue;", "before initialization"),
        ("read(2);", "read(2); final int64 badValue;", "initialized"),
    ]:
        require(PROGRAM.count(before) == 1, f"expected one final mutation site for {before!r}")
        rejected(compiler, app, src, PROGRAM.replace(before, after, 1), message)
        print("PASS", after, flush=True)
    put(src, PROGRAM)
    require(run(compiler, "run", cwd=app) == "42", "repair")
    run(compiler, "fmt", "--write", src, cwd=app)
    formatted = src.read_bytes()
    run(compiler, "fmt", "--write", src, cwd=app)
    run(compiler, "fmt", "--check", src, cwd=app)
    require(src.read_bytes() == formatted and run(compiler, "run", cwd=app) == "42", "format")
    put(src, PROGRAM)
    allocations(compiler, root, CONTROL)
    allocations(compiler, root)
    editor(compiler, app, src)
    put(src, EXTRA)
    require(run(compiler, "run", cwd=app) == "42", "composite finals")
    rejected(compiler, app, src, EXTRA.replace('changedValue = "changed"', 'dataValue = "changed"'), "final")
    rejected(compiler, app, src, EXTRA.replace('changedValue = "changed"', 'textValue2 = "changed"'), "final")
    rejected(compiler, app, src, EXTRA.replace("resolved = \"5\".parseInt64();", "resolved = \"5\".parseInt64(); resolved = 5;"), "final")
    print("PASS strings, inheritance, class copy, generics and nullability")
    rejected(compiler, app, src, EXTRA.replace("ratio.toInt64()", "unsignedValue.toInt64()"), "out of range")
    put(src, LIFETIME)
    require(run(compiler, "run", cwd=app) == "42", "closure, constructor unwinding and cancellation")
    allocations(compiler, root, EXTRA)
    allocations(compiler, root, LIFETIME)
    put(src, STORAGE)
    require(run(compiler, "run", cwd=app) == "42", "isolate-local statics and weak expiry")
    rejected(compiler, app, src, STORAGE.replace("weak Key keyView =", "final weak Key keyView ="), "final")
    print("PASS isolate statics and embedded key expiry")
    profiles(compiler, app, src)
    static_failure(compiler, app, src)
    packages(compiler, root, app, src)
    cases = Path(__file__).resolve().parent
    audit_compiler_cleanup(root, compiler, cases / "runtime/final_compiler.meo",
                           cases / "invalid/reject_final_field.meo",
                           cases / "invalid/reject_final_cycle.meo")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="final project ") as folder:
        verify(args.compiler.resolve(strict=True), Path(folder).resolve())
