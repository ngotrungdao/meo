"""Measure which Meo programs need installed packages during C emission."""
from pathlib import Path

TESTS = Path(__file__).resolve().parents[2]


import argparse
import shutil
import subprocess
import tempfile


BUFFER = 'NativeBuffer s_b = new NativeBuffer(1); s_b.readUtf8(0, 1);'
CASES = {
    "empty": "void main() {}",
    "byte length": 'void main() { "x".byteLength(); }',
    "checked conversion": "void main() { (42).toInt8(); }",
    "bool formatting": "void main() { true.toString(); }",
    "integer formatting": "void main() { (42).toString(); }",
    "integer interpolation": 'void main() { string v_s = `${42}`; }',
    "trim": 'void main() { " x ".trim(); }',
    "dead trim": 'void f() { " x ".trim(); } void main() {}',
    "uppercase": 'void main() { "x".toUpper(); }',
    "join": 'void main() { List<string> s_l = new List<string>(); s_l.join(","); }',
    "implicit native": "void main() { " + BUFFER + " }",
    "explicit native": "import std.native; void main() { " + BUFFER + " }",
    "unused text import": "import std.text; void main() {}",
}


def emit(compiler, root, name, program):
    source, output = root / "main.meo", root / "program.c"
    source.write_text(program, encoding="utf-8")
    result = subprocess.run([compiler, "--emit-c", source, output], cwd=root,
                            capture_output=True, text=True, timeout=30)
    if result.returncode == 0:
        return True
    if result.returncode != 1 or not result.stderr.strip():
        raise RuntimeError((name, result.returncode, result.stderr))
    print(f"  {name}  {result.stderr.strip().splitlines()[0]}")
    return False


def compare_arguments(compiler, cc, root):
    """Hold the import graph and the string value fixed across both calls."""
    shutil.copyfile(TESTS / "memory/allocations/providers/allocation_probe.c",
                    root / "probe.c")
    probe = root / "probe.exe"
    for call in ("v_s.byteLength()", "t.probeLength(v_s)"):
        program = ('import std.text as t; exception Wrong {} void main() { '
                   'string v_s = "abc".repeat(10); '
                   'if (' + call + ' != 30) { throw Wrong(); } }')
        if not emit(compiler, root, call, program):
            raise RuntimeError(call)
        subprocess.run([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-DMEO_COUNT_ATTEMPTS",
                        "probe.c", "-lm", "-o", probe], cwd=root, check=True, timeout=60)
        report = subprocess.check_output([probe, "count"], cwd=root, text=True,
                                         stderr=subprocess.STDOUT, timeout=10)
        print(call, report.strip())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cc", type=Path, help="Also compare allocation attempts for a Meo wrapper")
    args = parser.parse_args()
    installed = args.compiler.resolve()
    with tempfile.TemporaryDirectory() as directory:
        root = Path(directory)
        compiler = Path(shutil.copy2(installed, root))
        library = root / "stdlib"
        shutil.copytree(installed.parent / "stdlib", library)
        for missing in (None, "text/native/operations.h", "text/native/unicode/unicode_case_data.h",
                        "text/native/unicode", "native", "text", "."):
            print(f"Without stdlib/{missing}" if missing else "Control")
            target = library / missing if missing else None
            if target:
                target.rename(root / "held")
            try:
                failed = [name for name, program in CASES.items()
                          if not emit(compiler, root, name, program)]
                if not missing and failed:
                    raise RuntimeError(f"Broken control programs {failed}")
                print(f"  {len(CASES) - len(failed)}/{len(CASES)} emitted")
            finally:
                if target:
                    (root / "held").rename(target)

        # Distinguish loading the native implementation from parsing the Meo API.
        for package, cases in (("text", ["trim", "unused text import"]),
                               ("native", ["implicit native", "explicit native"])):
            path = library / package / "src" / package / "api.meo"
            saved = path.read_bytes()
            print(f"Invalid std.{package} API")
            try:
                path.write_text("module invalid syntax", encoding="utf-8")
                for name in cases:
                    print(name, emit(compiler, root, name, CASES[name]))
            finally:
                path.write_bytes(saved)

        # Compare two spellings against exactly the same added declaration.
        with (library / "text/src/text/api.meo").open("a", encoding="utf-8") as api:
            api.write("\npublic int64 probeLength(string v_s) { return v_s.byteLength(); }\n")
        direct = 'import std.text as t; void main() { t.probeLength("abc"); }'
        if not emit(compiler, root, "qualified", direct):
            raise RuntimeError("The added package function failed the control")
        method = 'import std.text as t; void main() { "abc".probeLength(); }'
        print("Added function emitted, method emitted", emit(compiler, root, "method", method))
        if args.cc:
            compare_arguments(compiler, args.cc.resolve(), root)


if __name__ == "__main__":
    main()
