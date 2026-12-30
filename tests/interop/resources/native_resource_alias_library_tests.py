#!/usr/bin/env python3
"""Check same-call factory alias cleanup in persistent library contexts."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
FIXTURES = ROOT / "tests"
from compiler_sources import sources
from tests.support.test_support import build_windows_executable


def check_library(compiler, cc):
    with tempfile.TemporaryDirectory(prefix="meo-library-resource-alias-") as directory:
        root = Path(directory)

        def run(command):
            result = subprocess.run([str(x) for x in command], cwd=root,
                                    capture_output=True, text=True, timeout=180)
            if result.returncode:
                raise RuntimeError(f"{command}: {result.returncode}\n{result.stdout}{result.stderr}")
            return result

        def build(output, inputs, includes):
            if os.name == "nt":
                build_windows_executable(compiler, output, inputs, root, include_dirs=includes)
            else:
                run([cc, "-std=c99", *(x for path in includes for x in ("-I", path)),
                     "-o", output, *inputs, "-lm", "-pthread"])

        suffix = ".exe" if os.name == "nt" else ""
        generator = root / ("generate" + suffix)
        includes = [ROOT / "compiler" / "include", ROOT / "compiler" / "src", ROOT / "compiler" / "src" / "core", ROOT / "driver", ROOT / "runtime"]
        units = [ROOT / "compiler" / "src" / "core" / "compiler.c"]
        units += [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
        build(generator, [FIXTURES / "interop/resources/providers/native_resource_alias_generate.c", *units], includes)
        run([generator])
        # Legitimate width-guard branch simulation: alter only the generated
        # native-result helper, leaving input checks and the host ABI intact.
        generated = root / "alias.c"
        code = generated.read_text(encoding="utf-8")
        helper = re.search(r"static uint64_t meo_native_uintmax_result\(uintmax_t value\) \{\n.*?\n\}",
                           code, re.DOTALL)
        guard = "if (UINTMAX_MAX > UINT64_MAX)"
        if not helper or helper.group().count(guard) != 1:
            raise RuntimeError("could not locate library nullable array result width guard")
        code = code.replace(helper.group(), helper.group().replace(guard, "if (1)", 1), 1)
        # Count only the dedicated converted c_int array allocation, not
        # unrelated list or runtime allocations.
        code, sites = re.subn(r"(_owned = )malloc(\([^;\n]+\);)", r"\1stage_malloc\2", code)
        if sites != 1:
            raise RuntimeError(f"expected one staged array allocation, found {sites}")
        generated.write_text(code, encoding="utf-8")
        probe = root / ("probe" + suffix)
        build(probe, [FIXTURES / "interop/resources/providers/native_resource_alias_probe.c"], [root])
        result = run([probe])
        if ("native factory result aliases a borrowed NativeResource handle" not in result.stderr
                or "invalid Unicode scalar" not in result.stderr
                or "unsupported C integer width for uintmax_t" not in result.stderr
                or "native owned output aliases an owned handle" not in result.stderr):
            raise RuntimeError(f"Missing library factory/validation diagnostics: {result.stderr}")
        if result.stdout:
            raise RuntimeError(f"fatal library call produced output: {result.stdout}")
        pointer = run([probe, "pointer"])
        if pointer.stdout or "invalid Unicode scalar" not in pointer.stderr:
            raise RuntimeError(f"missing pointer-out fatal diagnostic or unexpected output: "
                               f"{pointer.stdout}{pointer.stderr}")
        print("PASS library factory aliases: exactly-once free, poisoned context, unchanged output, allocation sweeps")
        print("PASS nullable wide struct arrays: discarded result and owned factory, fatal cleanup and allocation sweeps")
        print("PASS pointer-out with invalid nested char4: staged array and owner cleanup, poisoned context")
        print("PASS owned outputs: immediate registration, duplicate/borrow aliases, error status, fatal/exception cleanup, poisoned contexts and allocation sweeps")
        print("PASS owned-output alias ledger: [p,old,q], [p,p,q], [q,p,p], factory result vs outputs; each allocation freed exactly once, poisoned contexts")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    check_library(args.compiler.resolve(), args.cc.resolve())
