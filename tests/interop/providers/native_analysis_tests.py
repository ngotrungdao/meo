"""Read-only native package analysis through meo check and the editor protocol."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))


from contextlib import contextmanager
import os
import shutil
import subprocess
import tempfile

from tests.tooling.lsp.lsp_client import LspClient
from tests.tooling.lsp.lsp_feature_tests import position, test_uri
from tests.tooling.lsp.lsp_reuse_tests import frame


ENTRY = Path("src/addapp/main.meo")
APP = """module addapp;
extern "C" c_int simple_add(c_int aValue, c_int bValue);
void main() {
    unsafe { simple_add(4, 5); }
}
"""
LIBRARY = APP.replace("void main()", "public void library_entry()")
TEST = APP.replace("module addapp;", "module addapp_test;").replace(
    "void main()", "public bool test_sum()").replace("\n}", "\n    return true;\n}")
CLOSED = APP.replace("void main()", """extern "C" void release(c_inout uint8 p);
extern "C" c_int read_byte(c_in uint8 p);
void main()""").replace("simple_add(4, 5);", """simple_add(4, 5);
        own NativeResource rOwner = new NativeResource(null, release);
        read_byte(rOwner);""")
ARITY = "too many arguments to 'simple_add'"
UNSAFE = "call to external function 'simple_add' requires an unsafe block"


@contextmanager
def _server(compiler, root, env):
    client = LspClient([compiler, "lsp", "--stdio"], cwd=root, env=env)
    try:
        initialized = client.request("initialize", {"rootUri": test_uri(root), "capabilities": {}})
        if "result" not in initialized:
            raise RuntimeError(initialized)
        client.send_notification("initialized", {})
        yield client
        response = client.request("shutdown")
        if "error" in response or client._pending:
            raise RuntimeError((response, client._pending))
        client.send_notification("exit")
        if client.wait_exit():
            raise RuntimeError(client.stderr)
    finally:
        client.close()
    if client.stderr:
        raise RuntimeError(client.stderr)


def _update(client, uri, version, text):
    doc = {"uri": uri, "version": version}
    if text is None:
        client.send_notification("textDocument/didClose", {"textDocument": {"uri": uri}})
    elif version == 1:
        client.send_notification("textDocument/didOpen", {
            "textDocument": dict(doc, languageId="meo", text=text)})
    else:
        client.send_notification("textDocument/didChange", {
            "textDocument": doc, "contentChanges": [{"text": text}]})
    params = client.notification("textDocument/publishDiagnostics")["params"]
    if params["uri"] != uri or params["version"] != version:
        raise RuntimeError(f"stale diagnostics for {doc}: {params!r}")
    return params["diagnostics"]


def open_diagnostics(compiler, project, env=None):
    """Capture even a failing pre-fix diagnostic for the direct and dependency baselines."""
    project = Path(project).resolve()
    source = project / ENTRY
    with _server(compiler, project, env) as client:
        uri = test_uri(source)
        result = _update(client, uri, 1, source.read_text(encoding="utf8"))
        if _update(client, uri, 1, None):
            raise RuntimeError("closed prebuilt document retained diagnostics")
        return result


def _snapshot(root):
    return {path: (path.stat().st_mtime_ns, path.read_bytes() if path.is_file() else None)
            for path in [root, *root.rglob("*")]}


def _check(compiler, root, env, text, error=None, site=None):
    (root / ENTRY).write_bytes(text.encode())
    before = _snapshot(root)
    result = subprocess.run([compiler, "check"], cwd=root, env=env, capture_output=True)
    expected = f"main.meo:{position(text, site)['line']+1}: {error}".encode() if error else b""
    if (result.returncode != int(bool(error)) or result.stdout or
            (not error and result.stderr) or
            (error and not result.stderr.partition(b"\n")[0].rstrip().endswith(expected))):
        raise RuntimeError(f"expected {expected!r}, got {result!r}")
    if before != _snapshot(root):
        raise RuntimeError("meo check modified the prebuilt package")


def _edit(client, uri, version, text, error=None, site=None):
    diagnostics = _update(client, uri, version, text)
    if error:
        if (not diagnostics or diagnostics[0]["message"] != error or
                diagnostics[0]["range"]["start"] != position(text, site)):
            raise RuntimeError(f"expected {error} at {site}, got {diagnostics!r}")
    elif diagnostics:
        raise RuntimeError((uri, version, diagnostics))


def _symbols(client, uri, name, cancel=False):
    method = "textDocument/documentSymbol"
    params = {"textDocument": {"uri": uri}}
    if cancel:
        client.send_raw(frame(method, params, id="native") +
                        frame("$/cancelRequest", {"id": "native"}))
        cancelled = client.response("native")
        if cancelled.get("error", {}).get("code") != -32800:
            raise RuntimeError(cancelled)
    response = client.request(method, params)
    if not any(item["name"] == name and item["location"]["uri"] == uri
               for item in response["result"]):
        raise RuntimeError(f"{name} missing from {uri}: {response!r}")


def verify_analysis(compiler, project, env=None):
    """Use a created prebuilt project without altering its files or the caller's environment."""
    compiler = Path(compiler).resolve()
    with tempfile.TemporaryDirectory(prefix="meo-native-analysis-") as directory:
        work = Path(directory).resolve()
        # Windows locates Clang next to the compiler. POSIX can also use PATH or MEO_CLANG.
        exe = shutil.copy2(compiler, work / compiler.name)
        shutil.copytree(compiler.parent / "stdlib", work / "stdlib")
        isolated = dict(os.environ if env is None else env, PATH=str(work / "empty"))
        isolated.pop("MEO_CLANG", None)
        app = shutil.copytree(project, work / "app")
        lib = shutil.copytree(project, work / "library")
        manifest = lib / "meo.toml"
        manifest.write_bytes(manifest.read_bytes().replace(b'"application"', b'"library"'))
        test = app / "src/addapp_test/main.meo"
        test.parent.mkdir(exist_ok=True)
        test.write_bytes(TEST.encode())
        bad = APP.replace("4, 5", "4, 5, 6")
        wrong_type = APP.replace("4, 5", '"bad", 5')
        safe = APP.replace("unsafe { simple_add(4, 5); }", "simple_add(4, 5);")
        closed = "NativeResource 'rOwner' is closed"
        _check(exe, app, isolated, bad, ARITY, "6)")
        _check(exe, app, isolated, APP.replace("4, 5", ""), "too few arguments to 'simple_add'", "simple_add()")
        _check(exe, app, isolated, wrong_type, "expected int64, got string", '"bad"')
        _check(exe, app, isolated, APP.replace("4, 5", "null, 5"),
               "cannot assign null to int64", "null")
        discarded = APP.replace("void main()", 'extern "C" c_owned uint8 acquire();\nvoid main()')
        _check(exe, app, isolated, discarded.replace("simple_add(4, 5);", "acquire();"),
               "owned C pointer result requires a NativeResource constructor", "acquire(); }")
        _check(exe, app, isolated, safe, UNSAFE, "simple_add(4")
        _check(exe, app, isolated, CLOSED, closed, "rOwner);")
        _check(exe, app, isolated, CLOSED.replace("read_byte(rOwner);", "if (rOwner.isOpen()) { read_byte(rOwner); }"))
        _check(exe, app, isolated, APP)
        _check(exe, lib, isolated, LIBRARY)
        before = _snapshot(app), _snapshot(lib)

        # The editor owns one server per root. Keep one bad overlay open while
        # querying the other root with the same package name and relative paths.
        with _server(exe, app, isolated) as left, _server(exe, lib, isolated) as right:
            a, b, t = test_uri(app / ENTRY), test_uri(lib / ENTRY), test_uri(test)
            _edit(left, a, 1, APP)
            _edit(left, a, 2, bad, ARITY, "6)")
            _edit(right, b, 1, LIBRARY)
            _symbols(right, b, "library_entry", cancel=True)
            _edit(right, b, 2, LIBRARY.replace("4, 5", "4, 5, 6"), ARITY, "6)")
            _edit(left, a, 3, safe, UNSAFE, "simple_add(4")
            _edit(left, a, 4, CLOSED, closed, "rOwner);")
            _edit(left, a, 5, APP)
            _symbols(left, a, "main", cancel=True)
            _edit(left, a, 5, None)
            _edit(right, b, 3, LIBRARY)
            _edit(right, b, 3, None)
            _edit(left, t, 1, TEST)
            _edit(left, t, 2, TEST.replace("4, 5", "4, 5, 6"), ARITY, "6)")
            _edit(left, t, 3, TEST)
            _symbols(left, t, "test_sum")
            _edit(left, t, 4, TEST.replace("4, 5", "4, 5, 6"), ARITY, "6)")
            _edit(left, t, 4, None)
            _edit(left, t, 1, TEST)
            _edit(left, t, 1, None)
        if before != (_snapshot(app), _snapshot(lib)):
            raise RuntimeError("LSP modified a prebuilt package")
