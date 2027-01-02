"""Check each extracted rule without a C destination, then against both emitters."""
import argparse
from pathlib import Path
import subprocess

CASES = {
    "assignment": [
        ("missingValue = 1;", "unknown variable"),
        ("int64 xValue = 2;\nxValue ??= 3;\nmissing();", "conditional assignment requires"),
        ("own Map<int64,int64> items = new Map<int64,int64>();\nint64 nValue = items[1] ?? 1;", None),
        ("int64 nValue = 0;\nnValue ??= 1;", "conditional assignment requires"),
        ("own List<int64> aOwner = new List<int64>();\naOwner[0] ??= 1;", "conditional assignment requires"),
    ],
    "expression": [
        ("int64 xValue = missingValue;", "unknown variable"),
        ("own Map<int64,int64> items = new Map<int64,int64>();\nint64 yValue = items[0];", "expected non-null"),
        ("own Map<int64,int64> items = new Map<int64,int64>();\nint64 yValue = items[0] ?? 0;", None),
        ('int8 xValue = 1;\nint8 yValue = xValue;', None),
        ('string xValue = "x";\nint64 yValue = xValue;', "expected"),
        ('int64 xValue = "x";\nmissing();', "expected"),
        ('int64 bad() { return "x"; }@int64 xValue = bad();', "expected"),
    ],
    "conversion": [
        ("int64 xValue = 1;\nint8 yValue = xValue.toInt8();", None),
        ("int64 xValue = 1;\nint8 yValue = xValue.toInt8(1);", "numeric conversion"),
    ],
    "constructor": [
        ("class Pair { int64 nValue; constructor(int64 nValue) { this.nValue = nValue; } }@own Pair pOwner = new Pair(1);", None),
        ("class Pair { int64 nValue; constructor(int64 nValue) { this.nValue = nValue; } }@own Pair pOwner = new Pair();", "argument"),
        ("class Pair { int64 nValue; constructor(int64 nValue) { this.nValue = nValue; } }@own Pair pOwner = new Pair(1, 2);", "argument"),
        ("class Box { int64 nValue; }@own Box bOwner = new Box(1);", "expects no arguments"),
    ],
    "field": [
        ("class Box { int64 nValue; }@own Box bOwner = new Box();\nbOwner.nValue = 2;", None),
        ("class Box { int64 nValue; }@own Box bOwner = new Box();\nbOwner.missingValue = 2;", "field"),
        ('class Box { int64 nValue; }@own Box bOwner = new Box();\nbOwner.nValue = "x";', "expected"),
    ],
    "call": [
        ("void f() {}@f();", None),
        ("missing();", "unknown callable"),
        ("int64 nValue = 1;\nnValue();", "not callable"),
    ],
    "parameter": [
        ("alias Apply = int64 Function(int64); int64 f(int64 xValue) { return xValue; }@"
         "Apply callback = f;\ncallback(1);", None),
        ("alias Apply = int64 Function(int64); int64 f(int64 xValue) { return xValue; }@"
         "Apply callback = f;\ncallback();", "callable argument count"),
        ("alias Apply = int64 Function(int64); int64 f(int64 xValue) { return xValue; }@"
         "Apply callback = f;\ncallback(xValue = 1);", "do not have names"),
        ("int64 f(int64 xValue) { return xValue; }@int64 nValue = f(2);", None),
        ('int64 f(int64 xValue) { return xValue; }@int64 nValue = f("x");', "expected"),
        ("int64 f(int64 xValue) { return xValue; }@int64 nValue = f();", "argument"),
    ],
    "collection": [
        ("own List<int64> aOwner = new List<int64>();\naOwner.add(2);", None),
        ("own List<int64> aOwner = new List<int64>();\naOwner.reserve();", "reserve expects"),
        ("own List<int64> aOwner = new List<int64>();\naOwner.count(1);", "expects no arguments"),
        ("own List<int64> aOwner = new List<int64>();\naOwner.add();", "expects one argument"),
        ('own Map<string,int64> m = new Map<string,int64>();\nm.insert("a");', "expects 2"),
    ],
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("reference", "candidate", "probe", "save"):
        parser.add_argument("--" + key, type=Path, required=True)
    parser.add_argument("--family", choices=CASES)
    args = parser.parse_args()
    out = args.save.resolve()
    out.mkdir(parents=True)
    src, dst = out / "main.meo", out / "program.c"
    saved = b"last successful output"
    dst.write_bytes(saved)

    def invoke(tool, *flags):
        return subprocess.run([tool.resolve(), *flags], cwd=out, timeout=15, capture_output=True)

    for name, cases in CASES.items():
        if args.family and args.family != name:
            continue
        for i, (body, error) in enumerate(cases):
            prelude, _, statements = body.rpartition("@")
            text = prelude + "\nvoid main() {\n" + statements + "\n}\n"
            src.write_bytes(text.encode())
            ref = invoke(args.reference, "--emit-c", src, dst)
            if ref.returncode != int(bool(error)) or (error and error.encode() not in ref.stderr):
                raise RuntimeError((name, i, text, ref.stderr))
            if error and dst.read_bytes() != saved:
                raise RuntimeError("reference replaced output")
            saved = dst.read_bytes()
            check = invoke(args.probe, "--check", src)
            if (check.returncode, check.stdout, check.stderr) != (ref.returncode, ref.stderr, b""):
                raise RuntimeError((name, i, text, ref.stderr, check.returncode, check.stdout, check.stderr))
            if dst.read_bytes() != saved:
                raise RuntimeError("analysis changed output")
            current = invoke(args.candidate, "--emit-c", src, dst)
            if (current.returncode, current.stdout, current.stderr, dst.read_bytes()) != (
                    ref.returncode, ref.stdout, ref.stderr, saved):
                raise RuntimeError((name, i, ref.stderr, current.stderr))
        print("PASS", name, len(cases), flush=True)


if __name__ == "__main__":
    main()
