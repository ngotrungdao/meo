#!/usr/bin/env python3
"""Verify staged native array cleanup inside fatal library calls."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"
sys.path.insert(0, str(ROOT / "scripts"))
from compiler_sources import sources
from test_support import build_windows_executable


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="vo4-library-stage-") as directory:
        root = Path(directory)

        def run(command):
            result = subprocess.run([str(x) for x in command], cwd=root,
                                    capture_output=True, text=True, timeout=180)
            if result.returncode:
                raise RuntimeError(f"{command}: {result.returncode}\n{result.stdout}{result.stderr}")

        def build(output, inputs, includes):
            if os.name == "nt":
                build_windows_executable(compiler, output, inputs, root, include_dirs=includes)
            else:
                run([cc, "-std=c99", *(x for path in includes for x in ("-I", path)),
                     "-o", output, *inputs, "-lm", "-pthread"])

        suffix = ".exe" if os.name == "nt" else ""
        generator = root / ("generate" + suffix)
        includes = [ROOT / "compiler" / p for p in ("include", "src", "runtime")]
        units = [ROOT / "compiler" / "src" / "compiler.c"]
        units += [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
        build(generator, [FIXTURES / "library_stage_generate.c", *units], includes)
        run([generator])
        generated = root / "stage.c"
        text = generated.read_text(encoding="utf-8")
        # Instrument only generated staging sites and their dedicated destructor,
        # never unrelated runtime/provider allocations.
        text, sites = re.subn(r"(_owned = )malloc(\([^;\n]+\);)", r"\1stage_malloc\2", text)
        old = "static void vo_native_array_drop(void *slot) { free(*(void **)slot); }"
        if sites != 2 or text.count(old) != 1:
            raise RuntimeError(f"Unexpected staged array code: {sites} allocations, {text.count(old)} destructors")
        text = text.replace(old, old.replace("free(", "stage_free("))
        old = "void *grown = malloc(capacity * size);"
        if text.count(old) != 1:
            raise RuntimeError("Unexpected list allocation code")
        text = text.replace(old, "void *grown = direct_malloc(capacity * size);")
        generated.write_text(text, encoding="utf-8")
        probe = root / ("probe" + suffix)
        build(probe, [FIXTURES / "library_stage_probe.c"], [root])
        for fail_at in (0, 1, 2, 3):
            run([probe, fail_at])
        print("PASS library arrays: fatal result and staged/direct allocation failure cleanup")


if __name__ == "__main__":
    main()
