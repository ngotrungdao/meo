"""Check each extracted rule without a C destination, then against both emitters."""
import argparse
from pathlib import Path
import subprocess

CASES = {
    "assignment": [
        ("v_missing = 1;", "unknown variable"),
        ("int64 v_x = 2;\nv_x ??= 3;\nmissing();", "conditional assignment requires"),
        ("int64? v_n = null;\nv_n ??= 1;", None),
        ("int64 v_n = 0;\nv_n ??= 1;", "conditional assignment requires"),
        ("List<int64> s_a = new List<int64>();\ns_a[0] ??= 1;", "conditional assignment requires"),
    ],
    "expression": [
        ("int64 v_x = v_missing;", "unknown variable"),
        ("int64? v_x = null;\nint64 v_y = v_x;", "expected non-null"),
        ("int64? v_x = null;\nint64? v_y = v_x;", None),
        ('int8 v_x = 1;\nint8 v_y = v_x;', None),
        ('string v_x = "x";\nint64 v_y = v_x;', "expected"),
        ('int64 v_x = "x";\nmissing();', "expected"),
        ('int64 bad() { return "x"; }@int64 v_x = bad();', "expected"),
    ],
    "conversion": [
        ("int64 v_x = 1;\nint8 v_y = v_x.toInt8();", None),
        ("int64 v_x = 1;\nint8 v_y = v_x.toInt8(1);", "numeric conversion"),
    ],
    "constructor": [
        ("class Pair { int64 v_n; constructor(int64 v_n) { this.v_n = v_n; } }@Pair s_p = new Pair(1);", None),
        ("class Pair { int64 v_n; constructor(int64 v_n) { this.v_n = v_n; } }@Pair s_p = new Pair();", "argument"),
        ("class Pair { int64 v_n; constructor(int64 v_n) { this.v_n = v_n; } }@Pair s_p = new Pair(1, 2);", "argument"),
        ("class Box { int64 v_n; }@Box s_b = new Box(1);", "expects no arguments"),
    ],
    "field": [
        ("class Box { int64 v_n; }@Box s_b = new Box();\ns_b.v_n = 2;", None),
        ("class Box { int64 v_n; }@Box s_b = new Box();\ns_b.v_missing = 2;", "field"),
        ('class Box { int64 v_n; }@Box s_b = new Box();\ns_b.v_n = "x";', "expected"),
    ],
    "call": [
        ("void f() {}@f();", None),
        ("missing();", "unknown callable"),
        ("int64 v_n = 1;\nv_n();", "not callable"),
    ],
    "parameter": [
        ("alias Apply = int64 Function(int64); int64 f(int64 v_x) { return v_x; }@"
         "Apply v_f = f;\nv_f(1);", None),
        ("alias Apply = int64 Function(int64); int64 f(int64 v_x) { return v_x; }@"
         "Apply v_f = f;\nv_f();", "callable argument count"),
        ("alias Apply = int64 Function(int64); int64 f(int64 v_x) { return v_x; }@"
         "Apply v_f = f;\nv_f(v_x = 1);", "do not have names"),
        ("int64 f(int64 v_x) { return v_x; }@int64 v_n = f(2);", None),
        ('int64 f(int64 v_x) { return v_x; }@int64 v_n = f("x");', "expected"),
        ("int64 f(int64 v_x) { return v_x; }@int64 v_n = f();", "argument"),
    ],
    "collection": [
        ("List<int64> s_a = new List<int64>();\ns_a.add(2);", None),
        ("List<int64> s_a = new List<int64>();\ns_a.reserve();", "reserve expects"),
        ("List<int64> s_a = new List<int64>();\ns_a.count(1);", "expects no arguments"),
        ("List<int64> s_a = new List<int64>();\ns_a.add();", "expects one argument"),
        ('Map<string,int64> s_m = new Map<string,int64>();\ns_m.insert("a");', "expects 2"),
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
