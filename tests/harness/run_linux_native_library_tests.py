#!/usr/bin/env python3
"""Verify Linux emit-only static library provider inspection."""

import argparse
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--tcc", type=Path, required=True)
    args = parser.parse_args()
    compiler, tcc = args.compiler.resolve(), args.tcc.resolve()
    with tempfile.TemporaryDirectory(prefix="vo4-linux-native-libraries-") as directory:
        root = Path(directory)
        tmp = root / "temp"
        tmp.mkdir()
        env = dict(os.environ, VO4_TCC=str(tcc), TMPDIR=str(tmp))
        source, header, output = root / "main.vo4", root / "api.h", root / "main.c"
        source.write_text('extern "C" int64 add(int64 v_a, int64 v_b); '
                          'void main() { unsafe { print(add(1, 2)); } }', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n", encoding="utf-8")

        def run(*command, status=0, contains=None):
            result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                    capture_output=True, text=True, timeout=60)
            combined = result.stdout + result.stderr
            if result.returncode != status or (contains and contains not in combined) or "LeakSanitizer" in combined:
                raise RuntimeError(f"{command}: exit {result.returncode}\n{combined}")
            if list(tmp.iterdir()):
                raise RuntimeError(f"Native validation left temporary files: {list(tmp.iterdir())}")
            return result

        def make_archive(name, code):
            c, obj, archive = root / f"{name}.c", root / f"{name}.o", root / f"{name}.a"
            c.write_text(code, encoding="utf-8")
            run(tcc, "-std=c99", "-c", "-o", obj, c)
            run("ar", "rcs", archive, obj)
            return archive

        good = make_archive("good", "#include <stdint.h>\nint64_t add(int64_t a, int64_t b) { return a+b; }\n")
        weak = make_archive("weak", "#include <stdint.h>\n__attribute__((weak)) int64_t add(int64_t a, int64_t b) { return a+b; }\n")
        absent = make_archive("absent", "int other(void) { return 1; }\n")
        variable = make_archive("variable", "int add = 1;\n")
        base = [compiler, "--emit-c", "--c-header", header, source, output]

        def fail(expected, *libraries):
            output.write_text("preserved", encoding="utf-8")
            flags = [value for path in libraries for value in ("--native-lib", path)]
            run(*base, *flags, status=1, contains=expected)
            if output.read_text(encoding="utf-8") != "preserved":
                raise RuntimeError("Failed provider inspection modified generated output")

        run(*base)
        run(*base, "--native-lib", good)
        run(*base, "--native-lib", weak)
        probe = root / "library-allocation-probe"
        run(tcc, "-std=c99", "-I", ROOT / "compiler" / "src" / "driver", "-o", probe,
            ROOT / "tests" / "fixtures" / "linux_native_library_probe.c")
        succeeded, attempts = map(int, run(probe, good, 0, "none").stdout.split())
        if not succeeded or not attempts:
            raise RuntimeError("Library allocation probe did not exercise a successful validation")
        for failure in range(1, attempts + 1):
            succeeded, _ = map(int, run(probe, good, failure, "none").stdout.split())
            if succeeded:
                raise RuntimeError(f"Library allocation failure {failure} was not propagated")
        for failure in ("open", "fstat", "read", "eof", "close"):
            succeeded, _ = map(int, run(probe, good, 0, failure).stdout.split())
            if succeeded:
                raise RuntimeError(f"Library {failure} failure was not propagated")
        combined = run(probe, good, 0, "fstat-close")
        if (int(combined.stdout.split()[0]) or "could not inspect native library" not in combined.stderr or
                "could not close native library" not in combined.stderr):
            raise RuntimeError("Combined inspection and close failures were not reported")
        for behavior in ("eintr", "short"):
            if not int(run(probe, good, 0, behavior).stdout.split()[0]):
                raise RuntimeError(f"Native library read did not handle {behavior}")
        hardlink = root / "same.a"
        os.link(good, hardlink)
        run(*base, "--native-lib", good, "--native-lib", good, "--native-lib", hardlink)
        fail("multiple explicitly supplied native libraries provide", good, weak)
        fail("no explicitly supplied native library provides", absent)
        fail("not a function definition", variable)
        fail("could not open native library", root / "missing.a")
        fail("malformed, unsupported", root / "good.o")
        fail("could not inspect native library", root)
        fifo = root / "fifo"
        os.mkfifo(fifo)
        fail("could not inspect native library", fifo)
        corrupt = root / "corrupt.a"
        data = good.read_bytes()
        corrupt.write_bytes(data[:-1])
        fail("malformed, unsupported", corrupt)
        shared = root / "provider.so"
        run(tcc, "-shared", "-o", shared, root / "good.c")
        fail("malformed, unsupported", shared)
        subtract = make_archive("subtract", "#include <stdint.h>\nint64_t sub(int64_t a, int64_t b) { return a-b; }\n")
        source.write_text('extern "C" int64 add(int64 v_a, int64 v_b); '
                          'extern "C" int64 sub(int64 v_a, int64 v_b); void main() {}', encoding="utf-8")
        header.write_text("#include <stdint.h>\nint64_t add(int64_t, int64_t);\n"
                          "int64_t sub(int64_t, int64_t);\n", encoding="utf-8")
        run(*base, "--native-lib", good, "--native-lib", subtract)
        fail("no explicitly supplied native library provides 'sub'", good)
        source.write_text("void main() {}", encoding="utf-8")
        run(compiler, "--emit-c", "--native-lib", good, source, output)
        fail("malformed, unsupported", corrupt)
        print(f"PASS Linux static library inspection and {attempts} allocation failures")


if __name__ == "__main__":
    main()
