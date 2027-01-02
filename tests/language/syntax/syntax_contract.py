"""Phase 51 syntax contract through real projects and rollback."""
from pathlib import Path
import argparse
import subprocess
import tempfile


PROGRAM = """module syntaxcheck;
import std.console { print };
class Entry {}
alias Unary = int64 Function(int64);
int64 do(int64 value, {int64 object}) { return value + object; }
void main() {
    own Entry entryOwner = new Entry();
    weak Entry view = entryOwner as? Entry;
    final int64 ★ = 20;
    int64 object = 0;
    int64 value = do(★, object = 22);
    switch (value) {
        case 42: print(value + object);
        default: print(0);
    }
}
"""


def cases():
    for word in ("final", "alias", "own", "weak", "embed", "try", "catch",
                 "throw", "finally", "rethrow", "exception", "copy", "noncopyable", "borrow", "c_reply"):
        yield "int64 do(", "int64 " + word + "(", "expected an identifier"
    for gap in (" ", "\t", "\r\n", "/* gap */", "// gap\n"):
        yield "as?", "as" + gap + "?", "write 'as?'"
    for old, new in (
        ("print }", "print, }"),
        ("Function(int64)", "Function(int64,)"),
        ("object = 22)", "object = 22,\n /* gap */ )"),
        ("object})", "object,})"),
        ("object})", "object},)"),
        ("class Entry", "enum Color { Red, } class Entry"),
        ("class Entry", "class Box<T : value,> {} class Entry"),
        ("int64 object = 0;", "int64 object = switch (true) { default => 0, };"),
        ("int64 object = 0;", "own Unary f = (int64 x,) { return x; };"),
    ):
        yield old, new, "trailing comma"
    yield "20;", "0o8;", "digit"
    yield "20;", "1 << 64;", "invalid shift count"
    yield "20;", "1 >> 64;", "invalid shift count"
    yield "20;", "id <int64>(1);", "must touch"
    yield "20;", "id /* comment */ <int64>(1);", "must touch"
    yield "int64 object = 0;", "own Unary f = (int64 n) => n;", "braced body"
    yield "switch (value)", "object += 1; switch (value)", "compound assignment"


def verify(compiler, root):
    def invoke(cwd, *args):
        return subprocess.run([compiler, *args], cwd=cwd, text=True,
                              capture_output=True, timeout=90)

    result = invoke(root, "create", "cli", "syntaxcheck")
    assert result.returncode == 0, result
    app = root / "syntaxcheck"
    src = app / "src/syntaxcheck/main.meo"
    src.write_bytes(PROGRAM.encode())
    result = invoke(app, "build")
    assert result.returncode == 0, result
    exe = app / "build" / ("syntaxcheck" + compiler.suffix)
    result = invoke(app, "run")
    assert result.returncode == 0 and result.stdout.strip() == "42", result
    before = exe.read_bytes()
    for old, new, error in cases():
        assert old in PROGRAM
        src.write_bytes(PROGRAM.replace(old, new, 1).encode())
        for action in ("check", "build"):
            result = invoke(app, action)
            assert result.returncode and error in result.stderr and "main.meo:" in result.stderr, result
            assert exe.read_bytes() == before, action
    src.write_bytes(PROGRAM.encode())
    result = invoke(app, "run")
    assert result.returncode == 0 and result.stdout.strip() == "42", result
    print("PASS reserved names, Unicode, separators, casts, switch, diagnostics and rollback")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    with tempfile.TemporaryDirectory(prefix="meo syntax ") as folder:
        verify(parser.parse_args().compiler.resolve(strict=True), Path(folder))
