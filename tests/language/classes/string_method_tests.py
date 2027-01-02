"""Check string methods and the explicit std.text parsing adapters."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

import argparse
import re
import tempfile

from tests.support.test_support import run_command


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
    'toLowerLocale("tr")': '"ab"', 'toUpperLocale("tr")': '"AB"',
    'toTitleWords()': '"Ab"', 'toTitleWordsLocale("tr")': '"Ab"',
    'normalizeNFC()': '"ab"', 'normalizeNFD()': '"ab"',
    'normalizeNFKC()': '"ab"', 'normalizeNFKD()': '"ab"',
}
PARSERS = {name: "7" for name in ("Int8", "Int16", "Int32", "Int64",
                                 "UInt8", "UInt16", "UInt32", "UInt64")}
PARSERS.update(Float32="1.5", Float64="1.5", Bool="false", Char4="😀")

# One isolated call per spelling. Expected C helpers are checked as definitions,
# so an unselected dependency cannot pass just because a call mentions its name.
EXPECTATIONS = {
    "contains": ("bool", "meo_text_contains"),
    "containsAny": ("bool", "meo_text_contains_any"),
    "containsRune": ("bool", "meo_text_contains_rune"),
    "indexOf": ("int64", "meo_text_index_of"),
    "lastIndexOf": ("int64", "meo_text_last_index_of"),
    "count": ("int64", "meo_text_count"),
    "startsWith": ("bool", "meo_text_starts_with"),
    "endsWith": ("bool", "meo_text_ends_with"),
    "compare": ("int64", "meo_text_compare"),
    "byteLength": ("int64", None),
    "codePointCount": ("int64", "meo_text_code_point_count"),
    "slice": ("string", "meo_text_slice"),
    "trimPrefix": ("string", "meo_text_trim_prefix"),
    "trimSuffix": ("string", "meo_text_trim_suffix"),
    "trim": ("string", "meo_text_trim_into"),
    "trimSpace": ("string", "meo_text_trim_space"),
    "trimChars": ("string", "meo_text_trim_chars"),
    "trimLeft": ("string", "meo_text_trim_left"),
    "trimRight": ("string", "meo_text_trim_right"),
    "replace": ("string", "meo_text_replace_matches"),
    "replaceAll": ("string", "meo_text_replace_all"),
    "repeat": ("string", "meo_text_repeat"),
    "toUpper": ("string", "meo_text_to_upper"),
    "toLower": ("string", "meo_text_to_lower"),
    "toTitle": ("string", "meo_text_to_title"),
    "equalFold": ("bool", "meo_text_equal_fold"),
    "toLowerLocale": ("string", "meo_text_lower_locale"),
    "toUpperLocale": ("string", "meo_text_upper_locale"),
    "toTitleWords": ("string", "meo_text_title_words"),
    "toTitleWordsLocale": ("string", "meo_text_title_words_locale"),
    "normalizeNFC": ("string", "meo_text_nfc"),
    "normalizeNFD": ("string", "meo_text_nfd"),
    "normalizeNFKC": ("string", "meo_text_nfkc"),
    "normalizeNFKD": ("string", "meo_text_nfkd"),
}
for _suffix, _literal in PARSERS.items():
    _result_type, _helper = {
        "Int8": ("int8", "meo_text_try_parse_int64"),
        "Int16": ("int16", "meo_text_try_parse_int64"),
        "Int32": ("int32", "meo_text_try_parse_int64"),
        "Int64": ("int64", "meo_text_try_parse_int64"),
        "UInt8": ("uint8", "meo_text_try_parse_int64"),
        "UInt16": ("uint16", "meo_text_try_parse_int64"),
        "UInt32": ("uint32", "meo_text_try_parse_int64"),
        "UInt64": ("uint64", "meo_text_try_parse_uint64"),
        "Float32": ("float32", "meo_text_try_parse_float32"),
        "Float64": ("float64", "meo_text_try_parse_float64"),
        "Bool": ("bool", "meo_text_try_parse_bool"),
        "Char4": ("char4", "meo_text_try_parse_char4"),
    }[_suffix]
    EXPECTATIONS[f"parse{_suffix}()"] = (_result_type, _helper)
    EXPECTATIONS[f"tryParse{_suffix}()"] = (
        f"text.Parse{_suffix}Result", "meo_text_try_parse_uint64" if _suffix.startswith("UInt") else _helper)


SCALAR_DEPENDENCIES = {
    "contains": (), "containsRune": (), "containsAny": ("containsRune",),
    "indexOf": ("codePointCount",), "lastIndexOf": ("codePointCount",),
    "count": ("codePointCount",), "startsWith": (), "endsWith": (),
    "codePointCount": (), "compare": (),
}


def signature(call):
    name, arguments = call.split("(", 1)
    return name, arguments[:-1]


def program():
    yield "import std.text;"
    yield "exception Failed {}"
    yield "void check(bool okValue) { if (!okValue) { throw Failed(); } }"
    yield "void main() {"
    for method, result in METHODS.items():
        yield f'    check("ab".{method} == {result});'
    for suffix, literal in PARSERS.items():
        kind = suffix.lower()
        yield f'    {kind} field{kind} = "{literal}".parse{suffix}();'
        yield f'    text.Parse{suffix}Result try_{kind} = text.tryParse{suffix}("{literal}");'
        yield f'    check(field{kind}.toString() == "{literal}" && try_{kind}.success && try_{kind}.value == field{kind});'
        yield f'    text.Parse{suffix}Result invalid_{kind} = text.tryParse{suffix}("??"); check(!invalid_{kind}.success);'
        yield f'    bool seen_{kind} = false;'
        yield f'    try {{ "??".parse{suffix}(); }}'
        yield f'    catch (ConversionError error_{kind}) {{ seen_{kind} = true; }}'
        yield f'    check(seen_{kind});'
    yield "}"


def invalid_calls():
    for call in METHODS:
        name, params = call.split("(")
        arity = 0 if params == ")" else params.count(",") + 1
        yield f'"ab".{name}(' + ("" if arity else "1") + ")", f"expects {arity} argument(s)"
    for suffix in PARSERS:
        yield f'"7".parse{suffix}(1)', "expects 0 argument(s)"
        yield f'"7".tryParse{suffix}()', "unknown string method"
    yield '"ab".slice(startValue = 0, endValue = 1)', "string methods use positional arguments"
    yield '"7".parseInt64(radixValue = 10)', "string methods use positional arguments"
    yield 'inputs[0].trim()', "expected non-null string, got nullable string"
    yield 'textValue2?.trim()', "string methods use '.' on a non-null string"
    yield '"ab".contains(true)', "expected string, got bool"
    yield '"ab".slice(0,\n        true)', "expected int64, got bool"
    yield '"ab"?.trim()', "string methods use '.' on a non-null string"
    yield '"ab".parseInt64<int64>()', "is not generic"
    yield '"ab".toUpper<int64>()', "is not generic"
    yield '"ab".parseint64()', "unknown string method"
    yield '"ab".repeat("2")', "expected int64"
    yield '"ab".slice(0, "1")', "expected int64"
    yield '"ab".replace("a", "x", true)', "expected int64"
    yield '(42).toString(1)', "takes no arguments"
    yield 'true.toInt64()', "bool has no numeric conversions"


def interaction_program():
    return """exception Failed {}
void check(bool okValue) { if (!okValue) { throw Failed(); } }
alias TextReader = string Function();
alias Transform<T : value> = T Function(T);
T identity<T : value>(T itemValue) { return itemValue; }
string explode() { throw Failed(); }
class TextOps {
    int64 callsValue;
    static int64 initialized = seed();
    int64 run() { return 7; }
    int64 parseInt64() { return 99; }
    string next(string textValue2) { this?.callsValue = (this?.callsValue ?? 0) + 1; return textValue2; }
}
int64 seed() { return 12; }
string unused() { return "dead".normalizeNFKD(); }
void main() {
    string textValue2 = " 42 ";
    own TextReader readerOwner = () { return " 42 "; };
    check(readerOwner().trim().parseInt64() == 42);
    check(textValue2.trim().parseInt64() == 42);
    check(identity(textValue2.trim()).contains("42"));
    Transform<string> identityValue = identity;
    check((identityValue("callback") ?? "") == "callback");
    own TextOps ops = new TextOps();
    check(ops.parseInt64() == 99);
    check(ops.run() == 7 && TextOps.initialized == 12);
    string resultValue = ops.next("ab").replace(ops.next("a"), "x", 1);
    check(resultValue == "xb" && ops.callsValue == 2);
    bool caught = false;
    try { identity(explode()).trim(); }
    catch (Failed errorValue) { caught = true; }
    check(caught);
}
"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--owned-trim", action="store_true",
                        help="Expect the Phase 9.4 package result sink helper")
    args = parser.parse_args()
    expectations = dict(EXPECTATIONS)
    if args.owned_trim:
        expectations["trim"] = ("string", "meo_text_trim_into")
        expectations["trimSpace"] = ("string", "meo_text_trim_space")
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory).resolve()
        src, out, exe = (root / name for name in ("main.meo", "program.c", "check.exe"))
        emit = [args.compiler.resolve(), "--emit-c", src, out]
        # A combined program can hide a missing rule when another call
        # happens to select the same file. Check each method by itself.
        calls = {signature(method)[0]: f'"ab".{method}' for method in METHODS}
        calls.update({f"parse{suffix}()": f'"{literal}".parse{suffix}()'
                      for suffix, literal in PARSERS.items()})
        calls.update({f"tryParse{suffix}()": f'text.tryParse{suffix}("{literal}")'
                      for suffix, literal in PARSERS.items()})
        if len(calls) != 58 or set(calls) != set(expectations):
            raise RuntimeError("The method, signature and dependency inventory must contain the same 58 spellings")
        for call in calls:
            result_type, helper = expectations[call]
            src.write_text(("import std.text;\n" if call.startswith("tryParse") else "") +
                           f"{result_type} resultValue() {{ return {calls[call]}; }}\n"
                           f"void main() {{ {calls[call]}; }}", encoding="utf-8")
            for command in (emit, [args.cc.resolve(), "-std=c99", "-fsyntax-only",
                                   "-Werror=implicit-function-declaration", out]):
                status, text = run_command(command, root)
                if status:
                    raise RuntimeError(f"Isolated method {call}: {text}")
            code = out.read_text(encoding="utf-8")
            definition = None if helper is None else re.compile(
                r"(?m)^static\s+[^;\n]*\b" + re.escape(helper) + r"\s*\(")
            found = set(definition.findall(code)) if definition else set()
            if bool(found) != (helper is not None):
                raise RuntimeError(f"{call}: expected helper {helper!r}, found {found}")
            if call in SCALAR_DEPENDENCIES:
                selected = {name for name in SCALAR_DEPENDENCIES
                            if re.search(r"(?m)^static [^;\n]*\b" + expectations[name][1] + r"\(", code)}
                expected = {call, *SCALAR_DEPENDENCIES[call]}
                if selected != expected:
                    raise RuntimeError(f"{call}: expected {expected}, got {selected}")
                if "meo_text_trim_into(" in code or "meo_text_replace_matches(" in code:
                    raise RuntimeError(f"{call}: unrelated transformation selected")
            if "(" in call:
                result, arguments = call.split("(", 1)
                arguments = arguments[:-1]
            else:
                result, arguments = call, ""
            print(f"{call}: {result}({arguments}) -> {result_type}; helper={helper or 'none'}")
        src.write_text("\n".join(program()), encoding="utf-8")
        for command in (emit, [args.cc.resolve(), "-std=c99", "-DMEO_RUNTIME_VALIDATE",
                               out, "-lm", "-o", exe], [exe]):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"{command}: {status} {text}")
        saved = out.read_bytes()
        count = 0
        for call, expected in invalid_calls():
            source = "void main() {\n    string textValue2 = \"\"; own Map<int64,string> inputs = new Map<int64,string>();\n    " + call + ";\n}"
            src.write_text(source, encoding="utf-8")
            status, text = run_command(emit, root)
            # V1 reports file and line only. The multiline case points at the bad argument.
            line = 3 + call.count("\n")
            prefix = f"{src}:{line}: "
            if not out.is_file() or out.read_bytes() != saved:
                raise RuntimeError(f"Failed emit changed output for {call}")
            if status != 1 or not text.startswith(prefix) or expected not in text.splitlines()[0]:
                raise RuntimeError(f"{call}: expected {prefix}...{expected}, got {status} {text}")
            count += 1
        # Cross-feature program is emitted and linked as a whole so reachability,
        # initialization and argument evaluation share one graph.
        src.write_text(interaction_program(), encoding="utf-8")
        for command in (emit, [args.cc.resolve(), "-std=c99", "-DMEO_RUNTIME_VALIDATE",
                               out, "-lm", "-o", exe], [exe]):
            status, text = run_command(command, root)
            if status:
                raise RuntimeError(f"interaction program {command}: {status} {text}")
        code = out.read_text(encoding="utf-8")
        if "meo_text_nfkd" in code or "meo_text_normalize_nfkd" in code:
            raise RuntimeError("dead function's normalization helper was emitted")
        print(f"PASS {len(METHODS) + 2 * len(PARSERS)} string methods and parsing adapters with {count} diagnostics")


if __name__ == "__main__":
    main()
