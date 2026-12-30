#!/usr/bin/env python3
"""Verify exported C collection consumers and allocation failures under sanitizers."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import os
import subprocess
import sys
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--apple-leaks", action="store_true",
                        help="run macOS leaks at exit instead of ASan/UBSan")
    args = parser.parse_args()
    if sys.platform != "darwin" and not sys.platform.startswith("linux"):
        parser.error("requires Linux or macOS with Clang sanitizers")
    if args.apple_leaks and sys.platform != "darwin":
        parser.error("--apple-leaks requires macOS")
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    env = dict(os.environ, MEO_CLANG=str(cc),
               ASAN_OPTIONS="detect_leaks=" + ("0" if sys.platform == "darwin" else "1") +
                            ":halt_on_error=1",
               UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1")

    def run(command, cwd=ROOT, capture=False):
        return subprocess.run([str(x) for x in command], cwd=cwd, env=env, check=True,
                              text=True, stdout=subprocess.PIPE if capture else None, timeout=180)

    def check(executable):
        run([executable])
        if args.apple_leaks:
            report = run(["/usr/bin/leaks", "-q", "--atExit", "--", executable], capture=True)
            if "0 leaks for 0 total leaked bytes" not in report.stdout:
                raise RuntimeError(f"Missing clean leaks report for {executable}: {report.stdout}")

    if args.apple_leaks:
        print("macOS leaks at exit; no sanitizers", flush=True)
    else:
        print("ASan/UBSan enabled; " + ("macOS LSan disabled" if sys.platform == "darwin"
                                        else "Linux LSan enabled"), flush=True)
    with tempfile.TemporaryDirectory(prefix="meo-collection-sanitizers-") as directory:
        root = Path(directory)
        for name in ("inputs", "outputs", "box", "values", "opt", "edit"):
            package = root / name
            source = package / "src" / name / "lib.meo"
            source.parent.mkdir(parents=True)
            source.write_bytes((input_path(f'c_export_{name}.meo')).read_bytes())
            (package / "meo.toml").write_text(
                f"[package]\nname = '{name}'\nkind = 'library'\n", encoding="utf-8")
            bundle = Path(run([compiler, "build"], cwd=package, capture=True).stdout.strip())
            generated = package / "generated.c"
            run([compiler, "--emit-c", source, generated])
            flags = ["-O2", "-fno-omit-frame-pointer", "-I", package, "-I", bundle,
                     "-I", ROOT / "runtime", "-pthread"]
            if not args.apple_leaks:
                flags.extend(["-fsanitize=address,undefined", "-fno-sanitize-recover=all"])
            probe = package / "allocation"
            run([cc, *flags, input_path(f'c_export_{name}_allocation.c'), "-lm", "-o", probe])
            check(probe)
            obj = package / "generated.o"
            run([cc, *flags, "-DMEO_LIBRARY_RUNTIME", "-DMEO_RUNTIME_VALIDATE",
                 "-c", generated, "-o", obj])
            for language in ("c", "c++"):
                executable = package / ("consumer-" + language.replace("+", "p"))
                run([cc, *flags, "-x", language, input_path(f'c_export_{name}_consumer.c'),
                     "-x", "none", obj, "-lm", "-o", executable])
                check(executable)
            print(f"PASS {name}: optimized C/C++ consumers and allocation sweep", flush=True)


if __name__ == "__main__":
    main()
