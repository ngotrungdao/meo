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
public final int64 v_baseValue = v_four * 10;
final int64 v_four = 4;
final string v_expected = "Meo";
final bool v_enabled = (v_four == 4) && true;
final float64 v_half = 1.0 / 2.0;
class Player {
    public static final int64 v_base = v_baseValue;
    final string v_name = "Meo";
    final int64 v_id;
    constructor(int64 v_id) {
        if (v_id > 0) { this.v_id = v_id; }
        else { this.v_id = 2; }
    }
}
int64 final(int64 v_arg) { return v_arg; }
int64 read(final int64 v_arg) { return v_arg; }
void main() {
    final int64 v_n = read(2);
    final int64 v_point = v_n;
    int64 v_copy = v_point;
    v_copy = v_copy + 1;
    Player s_player = new Player(v_point);
    if (v_enabled && v_half == 0.5 && s_player.v_name == v_expected && v_copy == 3) {
        print(final(Player.v_base + s_player.v_id));
    }
}
"""


# Equivalent mutable program, compiled by the same toolchain on each host.
CONTROL = (PROGRAM[:PROGRAM.index("public final")] + PROGRAM[PROGRAM.index("class Player"):])
CONTROL = (CONTROL.replace("public static", "static").replace("v_base = v_baseValue", "v_base = 40")
           .replace('string v_name = "Meo";', 'string v_name;')
           .replace('if (v_id > 0)', 'this.v_name = "Meo"; if (v_id > 0)')
           .replace('v_enabled && v_half == 0.5 && s_player.v_name == v_expected',
                    'true && 0.5 == 0.5 && s_player.v_name == "Meo"')
           .replace("final ", ""))


EXTRA = """module finals;
import std.console { print };
enum Mode : uint8 { Red = 1, Blue = 2 }
flags Access { Read = 1, Write = 2 }
final Mode v_mode = Mode.Red;
final Access v_both = Access.Read | Access.Write;
final string v_text = "ready";
final int64 v_code = 42;
final bool v_short = true || (1 / 0 == 0);
final int8 v_min = -128;
final float32 v_ratio = 3.0 / 2.0;
final int64 v_converted = v_ratio.toInt64();
final uint64 v_unsigned = 18446744073709551615;
class Base {
    final int64 v_number;
    constructor(int64 v_n) { this.v_number = v_n; }
}
class Child extends Base {
    final string v_text;
    constructor(string v_text) { super(42); this.v_text = v_text; }
}
T identity<T : value>(final T v_item) { return v_item; }
int64 final() { return 42; }
void main() {
    final int64? v_null = null;
    final string v_data = v_text;
    string v_changed = v_data;
    v_changed = "changed";
    Child s_source = new Child(v_data);
    Child w_source = s_source;
    Child s_copy = new Child.copy(w_source) ?? new Child("");
    if (v_mode == Mode.Red && v_both.has(Access.Read) && v_short &&
        v_converted == 1 && v_null == null && v_min == -128 && v_ratio == 1.5 &&
        s_copy.v_text == "ready" && identity(s_copy.v_number) == final()) {
        print(v_code);
    }
}
"""


LIFETIME = """module finals;
import std.console { print };
exception Stop {}
alias Reader = int64 Function();
class Ticket {
    final string v_text;
    final int64 v_id;
    constructor(int64 v_n) {
        this.v_text = "id:" + v_n.toString();
        if (v_n == 1) { throw Stop(); }
        this.v_id = v_n;
    }
}
void main() {
    try { Ticket s_bad = new Ticket(1); }
    catch (Stop v_error) {}
    Ticket s_ticket = new Ticket(42);
    final int64 v_id = s_ticket.v_id;
    Reader s_read = () { return v_id; };
    {
        Task<void> s_work = async {
            final string v_hold = "hold" + v_id.toString();
            yield();
            yield();
        };
        yield();
    }
    yield();
    if (s_ticket.v_text == "id:42") { print(s_read()); }
}
"""


STORAGE = """module finals;
import std.console { print };
final int64 v_answer = 42;
class State {
    static int64 v_local = v_answer;
    static final int64 v_first = State.v_local;
    final int64 v_number = v_answer;
}
class Key { final string v_caption = "key"; }
void main() {
    State.v_local = 7;
    final int64 v_here = State.v_first;
    Isolate<int64> s_child = isolate { return State.v_first; };
    Map<embed Key, weak State> s_map = new Map<embed Key, weak State>();
    Key w_key = null;
    {
        State s_target = new State();
        State w_target = s_target;
        s_map.insert(new Key(), w_target);
        for (Key w_item in s_map) { w_key = w_item; }
        if (w_key == null) { return; }
    }
    final int64 v_there = await s_child;
    if (w_key == null && s_map.isEmpty() && v_here == 7 && v_there == v_answer) {
        print(v_there);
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
                text = PROGRAM.replace("v_four = 4;", "v_four = 1 / 0;") if version == 2 else PROGRAM
                client.send_notification("textDocument/didChange", {"textDocument": dict(uri=uri, version=version),
                                         "contentChanges": [{"text": text}]})
            diagnostics = client.notification("textDocument/publishDiagnostics",
                lambda m: m["params"]["uri"] == uri)["params"]["diagnostics"]
            require(bool(diagnostics) == (version == 2), diagnostics)
        for name in ("v_four", "v_point", "v_arg"):
            request = dict(textDocument={"uri": uri}, position=position(PROGRAM, name, 1))
            definition = client.request("textDocument/definition", request)
            require(definition.get("result", {}).get("uri") == uri, definition)
            hover = client.request("textDocument/hover", request)
            require("final " in str(hover), hover)
            if name == "v_four":
                require("v_four = 4" in str(hover), hover)
            refs = client.request("textDocument/references", dict(request, context={"includeDeclaration": True}))
            require(len(refs["result"]) >= 2, refs)
            result = client.request("textDocument/rename", dict(request, newName="v_renamed"))
            require(str(result).count("v_renamed") >= 2, result)
        completion = client.request("textDocument/completion", dict(
            textDocument={"uri": uri}, position=position(PROGRAM, "int64 v_copy = v_point", len("int64 v_copy = v_p"))))
        require(any(i["label"] == "v_point" for i in completion["result"]["items"]), completion)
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
    put(pkg / "src/sizes/units.meo", "module sizes;\npublic final int64 v_kib = 1024;\n")
    put(pkg / "src/sizes/values.meo",
        "module sizes;\nfinal int64 v_hidden = 42;\npublic final int64 v_mib = v_kib * v_kib;\n")
    with (app / "meo.toml").open("a") as manifest:
        manifest.write('\n[dependencies]\nsizes={path="../sizes"}\n')
    for declaration, name in [("import sizes as sz;", "sz.v_mib"), ("import sizes { v_mib };", "v_mib")]:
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
            textDocument={"uri": uri}, position=position(code, "print(v_mib", 7)))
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
    good = 'module sizes;\nexport "C" int64 good() { final int64 v_n = 42; return v_n; }\n'
    put(api, good)
    run(compiler, "build", cwd=pkg)

    def published():
        return {p.relative_to(pkg): p.read_bytes() for p in (pkg / "build").rglob("*") if p.is_file()}

    previous = published()
    require(previous, "missing published library")
    put(api, good.replace("return v_n;", "v_n = 3; return v_n;"))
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
    static int64 v_attempts = 0;
    static final string v_name = load();
}
string load() {
    State.v_attempts = State.v_attempts + 1;
    final string v_local = "allocated" + State.v_attempts.toString();
    throw Stop();
}
void main() {
    try { print(State.v_name); } catch (Stop v_stop) {}
    try { print(State.v_name); } catch (InitializationException v_failed) {
        print(State.v_attempts);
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
        ("final int64 v_n", "final final int64 v_n", "expected an identifier"),
        ("Player s_player =", "final Player s_player =", "final"),
        ("v_four = 4;", "v_four = read(4);", "compile-time"),
        ("v_four = 4;", "v_four = v_baseValue;", "v_baseValue -> v_four -> v_baseValue"),
        ("v_four = 4;", "v_four = 1 / 0;", "division by zero"),
        ("v_four = 4;", "v_four = 9223372036854775807 + 1;", "overflow"),
        ("read(2);", "read(2); v_n = 3;", "final"),
        ("read(final int64 v_arg) {", "read(final int64 v_arg) { v_arg = 2;", "final"),
        ("if (v_enabled", "s_player.v_id = 3; if (v_enabled", "final"),
        ("v_copy = v_copy + 1;", "v_point = 3;", "final"),
        ("v_base = v_baseValue;", "v_base = Player.v_base + 1;", "circular static"),
        ("v_copy = v_copy + 1;", "Player.v_base = 3;", "final"),
        ("else { this.v_id = 2; }", "", "must initialize"),
        ("this.v_id = 2;", "this.v_id = 2; this.v_id = 3;", "reinitialize"),
        ("this.v_id = 2;", "this.v_id = this.v_id;", "before initialization"),
        ("read(2);", "read(2); final int64 v_bad;", "initialized"),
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
    rejected(compiler, app, src, EXTRA.replace('v_changed = "changed"', 'v_data = "changed"'), "final")
    rejected(compiler, app, src, EXTRA.replace('v_changed = "changed"', 'v_text = "changed"'), "final")
    rejected(compiler, app, src, EXTRA.replace("v_null = null;", "v_null = null; v_null ??= 5;"), "final")
    print("PASS strings, inheritance, class copy, generics and nullability")
    rejected(compiler, app, src, EXTRA.replace("v_ratio.toInt64()", "v_unsigned.toInt64()"), "out of range")
    put(src, LIFETIME)
    require(run(compiler, "run", cwd=app) == "42", "closure, constructor unwinding and cancellation")
    allocations(compiler, root, EXTRA)
    allocations(compiler, root, LIFETIME)
    put(src, STORAGE)
    require(run(compiler, "run", cwd=app) == "42", "isolate-local statics and weak expiry")
    rejected(compiler, app, src, STORAGE.replace("Key w_key =", "final Key w_key ="), "final")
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
