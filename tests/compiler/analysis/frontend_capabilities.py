"""Exercise equivalent value contracts through five call paths on matched builds."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import json
import os

from tests.compiler.analysis.frontend_baseline import check, ledger, run

ROOT = TESTS.parent
HEADER = """import std.console { print };
interface Echo<T : value> { T echo(T inputValue); }
class Impl implements Echo<string> {
    string echo(string inputValue) { return inputValue; }
}
alias Apply<T : value> = T Function(T);
string direct(string inputValue) { return inputValue; }
T keep<T : value>(T inputValue) { return inputValue; }
void main() {
    own Impl impl = new Impl();
    weak Echo<string> echo = &impl;
    Apply<string> apply = keep<string>;
    string inputValue = "saved";
"""
PATHS = {
    "ordinary": "direct(inputValue)",
    "inferred": "keep(inputValue)",
    "explicit": "keep<string>(inputValue)",
    "interface": '(echo?.echo(inputValue) ?? "expired")',
    "alias": '(apply(inputValue) ?? "expired")',
}


def library_trace(tool):
    # The generated C quotes the absolute stdlib path as octal bytes.
    path = (tool.resolve().parent / "stdlib").as_posix() + "/"
    return "".join("\\%03o" % byte for byte in path.encode()).encode("ascii")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("reference", "candidate", "save"):
        parser.add_argument("--" + key, type=Path, required=True)
    args = parser.parse_args()
    out = args.save.resolve()
    out.mkdir(parents=True)
    src, generated = out / "main.meo", out / "program.c"
    cc = ["/usr/bin/clang"]
    if os.name == "nt":
        tool = args.candidate.resolve().parent
        bins = tool / "llvm/bin"
        cc = [bins / "clang.exe", "--no-default-config", "--target=x86_64-w64-windows-gnu",
              "--sysroot=" + str(tool / "mingw"), "--ld-path=" + str(bins / "ld.lld.exe"),
              "-rtlib=libgcc", "-static"]
    good = HEADER + "".join(f"    string field{k} = {v};\n" for k, v in PATHS.items())
    good += '    inputValue = "changed";\n'
    good += "".join(f"    print(field{k});\n" for k in PATHS) + "}\n"
    results = {}
    for label in ("reference", "candidate"):
        cmd = [getattr(args, label).resolve(), "--emit-c", src, generated]
        src.write_bytes(good.encode())
        run(cmd, out)
        before = generated.read_bytes()
        if label == "reference":
            (out / "reference.c").write_bytes(before)
        else:
            previous = (out / "reference.c").read_bytes()
            expected = previous.replace(library_trace(args.reference), library_trace(args.candidate))
            check(before == expected, "C output changed beyond the installation path")
        exe = out / (label + ".exe")
        run([*cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
             "-DMEO_REPORT_LIVE_BYTES", "-I", out, ROOT / "tests/memory/allocations/providers/allocation_probe.c",
             "-lm", "-o", exe], out)
        result = ledger(exe, out, "\n".join(["saved"] * len(PATHS)), ["count"])
        result["errors"] = {}
        for key, call in PATHS.items():
            src.write_bytes((HEADER + "    int64 badValue = " + call + ";\n}\n").encode())
            p, _ = run(cmd, out, 1)
            check("expected int64, got string" in p.stderr, (key, p.stderr))
            check(generated.read_bytes() == before, key)
            result["errors"][key] = p.stderr.split(src.name, 1)[1].strip()
        results[label] = result
    check(results["reference"] == results["candidate"], results)
    (out / "results.json").write_text(json.dumps(results, indent=2), encoding="utf8")
    print("PASS", len(PATHS), "call paths, rejection parity and counted runtime", result)


if __name__ == "__main__":
    main()
