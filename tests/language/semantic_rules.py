"""Phase 32 CLI conformance, release/debug rollback and compiler cleanup."""
from pathlib import Path
import sys

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.language.expression_cases import expression_cases

import argparse
import json
import re
import tempfile

from tests.support.project import invoke
from tests.support.allocations import audit_allocations, audit_compiler_cleanup
from tests.support.rollback import PublishedProject

CASES = TESTS / "language/semantic_rules.json"
PREFIX = "module sample;\nimport std.console { print };\n"
GOOD = 'void main() { print(17); }'
OUTPUT = {8: "1", 9: "1", 10: "1", 11: "1", 19: "7", 23: "42", 24: "42", 25: "42",
          36: "1", 37: "1", 38: "1", 39: "1", 40: "A", 41: "A", 42: "true", 43: "true",
          44: "1\n5", 46: "2", 51: "1", 54: "1", 58: "42", 59: "42", 60: "7", 61: "7", 62: "3",
          63: "-128", 64: "1", 65: "1", 66: "1114111", 75: "1", 76: "42",
          79: "0\n0", 80: "7", 82: "42", 84: "42", 85: "1", 87: "true",
          91: "11\n22", 92: "-128\n127"}
ERROR = {
    **dict.fromkeys((1, 2, 3, 4), "must initialize final"),
    5: "before initializing final", 6: "read before initialization", 7: "read before initialization",
    **dict.fromkeys(range(12,15), "cannot be used inside a class"),
    **dict.fromkeys(range(15,19), "static methods require"),
    20: "requires a nullable", 21: "static method references", 22: "static properties",
    26: "non-exhaustive switch", 27: "duplicate switch", 28: "requires an enclosing",
    29: "rethrow is only", 30: "throw requires", 31: "must return int64", 32: "cannot compare bool",
    33: "cannot compare weak reference", 34: "int8 literal is out of range", 35: "float32 literal is out of range",
    45: "duplicate function", 47: "may suspend", 48: "unknown value type", 49: "expected ';'", 50: "expected ';'",
    52: "must initialize final", 53: "cannot reinitialize", 55: "capture",
    56: "cannot be used inside a class", 57: "cannot be used inside a class",
    67: "Unicode scalar", 68: "out of range", 69: "final expression",
    70: "expected ';', got 'aOwner'", 71: "unknown class 'var'", 72: "expected", 73: "expected", 74: "must initialize final",
    77: "static methods require", 78: "Unicode scalar", 81: "cannot match", 83: "capture",
    86: "duplicate switch", 88: "int8 literal is out of range",
    89: "enum value methods do not accept weak access or arguments",
    90: "embedded field 'itemChild' requires new One()",
    93: "int8 literal is out of range", 94: "cannot construct abstract class",
    95: "expected weak reference to 'Item', got 'Other'", 96: "async requires a strong",
    97: "expected non-null int64, got nullable int64",
}
GROUPS = {
    "finals": (*range(1, 12), *range(51, 56), 74, 75, 83, 84, 85),
    "records": (*range(12, 15), *range(56, 60), 79),
    "static": (*range(15, 23), 60, 61, 77),
    "switch": (*range(23, 28), 62, 76, 80, 81, 82, 86),
    "checks": (*range(28, 36), 63, 64, 88, 89, 90, 91, 92, 93, 94, 95, 96, 97),
    "exceptions": (*range(36, 40), 65),
    "constants": (*range(40, 44), 66, 67, 68, 69, 78, 87),
    "syntax": (*range(44, 51), *range(70, 74)),
    "quick": (1, 12, 15, 23, 34, 40),
}


def project(root, compiler, cases, groups):
    invoke(root, compiler, "create", "cli", "sample")
    app = root / "sample"
    src = app / "src/sample/main.meo"

    def publish(program, output):
        return PublishedProject.publish(app, compiler, src, PREFIX + program, output)

    published = publish(GOOD, "17")
    for case in cases:
        n = case["id"]
        if n in ERROR:
            src.write_text(PREFIX + case["source"], encoding="utf8")
            published.reject(n, ERROR[n], line=7 if n == 94 else None)
            if n in (1, 15, 27, 31, 34, 74, 89, 90, 93, 94, 95, 96, 97):
                raw = root / "main.meo"
                raw.write_text(PREFIX.split("\n", 1)[1] + case["source"], encoding="utf8")
                diagnostic = None
                for command in (("check", raw), ("--emit-c", raw, root / "bad.c")):
                    failed = invoke(root, compiler, *command, status=1)
                    message = re.search(r"main\.meo:\d+:[^\n]*", failed.stderr)
                    if (not message or ERROR[n] not in message[0] or
                            (diagnostic and message[0] != diagnostic) or (root / "bad.c").exists()):
                        raise RuntimeError((n, diagnostic, failed))
                    diagnostic = message[0]
    if {"quick", "project", "checks"}.intersection(groups):
        count = 0
        for name, program, error in expression_cases():
            if groups == ["quick"] and name not in (
                    "local-comparison", "fallback", "method", "owner-store-v-direct",
                    "owner-switch-argument", "owner-inline-argument", "embedded-create-generic",
                    "view-offset", "native-array-scalar", "runtime-resize-type", "native-slot-value",
                    "native-output-role", "template-weak", "constructor-list-identity", "record-result-place"):
                continue
            src.write_text(PREFIX + program, encoding="utf8")
            published.reject(name, error)
            count += 1
        print("PASS expression matrix", count, flush=True)
    published.verify("17")
    for case in cases:
        n = case["id"]
        if n in OUTPUT:
            publish(case["source"], OUTPUT[n])
    if "project" in groups or "checks" in groups:
        publish("""
class Box { int64 nValue; }
T identity<T : value>(T inputValue) { return inputValue; }
int64 take(int64 nValue) { return nValue; }
void main() {
    own Map<int64,int64> missing = new Map<int64,int64>();
    own List<int64> valuesOwner = new List<int64>();
    valuesOwner.add(identity<int64>(1 + 2));
    own Box boxOwner = new Box();
    boxOwner.nValue = take(missing[0] ?? valuesOwner[0]);
    bool okValue = !(boxOwner.nValue == 0);
    own Task<int64> job = async { return 2 + 3; };
    int64 answerValue = await job;
    print(okValue);
    print(boxOwner.nValue + answerValue);
    int8 min = -128;
    print(min);
}
""", "true\n8\n-128")
    if any(case["id"] == 61 for case in cases):
        pkg = root / "helpers"
        (pkg / "src/helpers").mkdir(parents=True)
        (pkg / "meo.toml").write_text('[package]\nname="helpers"\nkind="library"\n', encoding="utf8")
        (pkg / "src/helpers/types.meo").write_text(
            "module helpers; public enum Mode { A, B } "
            "public class Calc { static int64 get() { return 7; } }", encoding="utf8")
        with (app / "meo.toml").open("a", encoding="utf8") as manifest:
            manifest.write('\n[dependencies]\nhelpers={path="../helpers"}\n')
        imported = ("import helpers as h;\nfinal bool sameValue = h.Mode.A == h.Mode.A;\n"
                    "void main() { if (sameValue) { print(h.Calc.get()); } }")
        prior = publish(imported, "7")
        src.write_text(PREFIX + imported.replace("Calc.get", "Calc?.get"), encoding="utf8")
        prior.reject("imported", ERROR[15])
        prior.verify("7")
        publish(imported, "7")
    publish(GOOD, "17")
    print("PASS Phase 32 project checks", len(cases), flush=True)


def audit(root, compiler, cases):
    failures = []
    for case in cases:
        path = root / f"case{case['id']}.meo"
        path.write_text(PREFIX.split("\n", 1)[1] + case["source"], encoding="utf8")
        if case["id"] in ERROR:
            failures.append(path)
        if case["id"] == 10:
            good = path
    audit_allocations(root, compiler, good, OUTPUT[10])
    audit_compiler_cleanup(root, compiler, good, *failures)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--only", nargs="+", choices=[*GROUPS, "project", "allocations"])
    args = parser.parse_args()
    c = args.compiler.resolve(strict=True)
    cases = json.loads(CASES.read_text(encoding="utf8"))
    for case in cases:
        if "fixture" in case:
            case["source"] = (TESTS / case["fixture"]).read_text(encoding="utf8")
    assert set(OUTPUT).isdisjoint(ERROR) and set(OUTPUT) | set(ERROR) == {case["id"] for case in cases}
    with tempfile.TemporaryDirectory(prefix="phase32-") as folder:
        root = Path(folder)
        if args.only != ["allocations"]:
            chosen = args.only or ["project"]
            project(root, c, [case for case in cases if "project" in chosen or any(
                case["id"] in GROUPS.get(group, ()) for group in chosen)], chosen)
        if not args.only or "allocations" in args.only:
            audit(root, c, cases)
