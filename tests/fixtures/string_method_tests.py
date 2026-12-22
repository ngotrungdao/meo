"""Check the public string method surface without importing any package."""
import argparse
from pathlib import Path
import tempfile

from test_support import run_command


# All calls use "ab" as receiver. Keep this independent of the compiler table.
METHODS = {
    'contains("b")': 'true', 'containsAny("cb")': 'true', 'containsRune(97)': 'true',
    'indexOf("b")': '1', 'lastIndexOf("a")': '0', 'count("")': '3',
    'startsWith("a")': 'true', 'endsWith("b")': 'true', 'compare("ac")': '-1',
    'byteLength()': '2', 'codePointCount()': '2', 'slice(0, 1)': '"a"',
    'trimPrefix("a")': '"b"', 'trimSuffix("b")': '"a"', 'trim()': '"ab"',
    'trimSpace()': '"ab"', 'trimChars("ab")': '""', 'trimLeft("a")': '"b"',
    'trimRight("b")': '"a"', 'replace("a", "x", 1)': '"xb"',
    'replaceAll("", ".")': '".a.b."', 'repeat(2)': '"abab"',
    'toUpper()': '"AB"', 'toLower()': '"ab"', 'toTitle()': '"AB"', 'equalFold("AB")': 'true',
}
PARSERS = {name: "7" for name in ("Int8", "Int16", "Int32", "Int64",
                                 "UInt8", "UInt16", "UInt32", "UInt64")}
PARSERS.update(Float32="1.5", Float64="1.5", Bool="false", Char4="😀")


def program():
    yield "exception Failed {}"
    yield "void check(bool v_ok) { if (!v_ok) { throw Failed(); } }"
    yield "void main() {"
    for method, result in METHODS.items():
        yield f'    check("ab".{method} == {result});'
    for suffix, literal in PARSERS.items():
        kind = suffix.lower()
        yield f'    {kind} v_{kind} = "{literal}".parse{suffix}();'
        yield f'    {kind}? v_try_{kind} = "{literal}".tryParse{suffix}();'
        yield f'    check(v_{kind}.toString() == "{literal}" && v_try_{kind} == v_{kind});'
        yield f'    check("??".tryParse{suffix}() == null);'
        yield f'    bool v_seen_{kind} = false;'
        yield f'    try {{ "??".parse{suffix}(); }}'
        yield f'    catch (ConversionError v_error_{kind}) {{ v_seen_{kind} = true; }}'
        yield f'    check(v_seen_{kind});'
    yield "}"


def invalid_calls():
    for call in METHODS:
        name, params = call.split("(")
        arity = 0 if params == ")" else params.count(",") + 1
        yield f'"ab".{name}(' + ("" if arity else "1") + ")", f"expects {arity} argument(s)"
    for suffix in PARSERS:
        for prefix in ("parse", "tryParse"):
            yield f'"7".{prefix}{suffix}(1)', "expects 0 argument(s)"
    yield '"ab".slice(v_start = 0, v_end = 1)', "string methods use positional arguments"
    yield '"ab"?.trim()', "string methods use '.' on a non-null string"
    yield '"ab".toUpper<int64>()', "is not generic"
    yield '"ab".parseint64()', "unknown string method"
    yield '"ab".repeat("2")', "expected int64"
    yield '(42).toString(1)', "takes no arguments"
    yield 'true.toInt64()', "bool has no numeric conversions"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        src, out, exe = (root / name for name in ("main.vo4", "program.c", "check.exe"))
        emit = [args.compiler.resolve(), "--emit-c", src, out]
        # A combined program can hide a missing rule when another call
        # happens to select the same file. Check each method by itself.
        calls = [f'"ab".{method}' for method in METHODS]
        calls.extend(f'"{literal}".{prefix}{suffix}()' for suffix, literal in PARSERS.items()
                     for prefix in ("parse", "tryParse"))
        for call in calls:
            src.write_text(f"void main() {{ {call}; }}", encoding="utf-8")
            for command in (emit, [args.cc.resolve(), "-std=c99", "-fsyntax-only",
                                   "-Werror=implicit-function-declaration", out]):
                status, text = run_command(command, root)
                if status:
                    raise RuntimeError(f"Isolated method {call}: {text}")
        src.write_text("\n".join(program()), encoding="utf-8")
        for command in (emit, [args.cc.resolve(), "-std=c99", "-DVO4_RUNTIME_VALIDATE",
                               out, "-lm", "-o", exe], [exe]):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status} {text}")
        saved = out.read_bytes()
        count = 0
        for call, expected in invalid_calls():
            src.write_text("void main() {\n    " + call + ";\n}", encoding="utf-8")
            status, text = run_command(emit, root)
            if status != 1 or expected not in text or ":2:" not in text or out.read_bytes() != saved:
                raise RuntimeError(f"Unexpected result for {call}: {status} {text}")
            count += 1
        print(f"PASS {len(METHODS) + 2 * len(PARSERS)} string methods and {count} diagnostics")


if __name__ == "__main__":
    main()
