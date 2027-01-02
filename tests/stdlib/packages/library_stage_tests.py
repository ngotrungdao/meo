#!/usr/bin/env python3
"""Verify staged native array cleanup inside fatal library calls."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = TESTS.parent
FIXTURES = ROOT / "tests"
from compiler_sources import sources
from tests.support.test_support import build_windows_executable


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc = args.compiler.resolve(), args.cc.resolve()
    with tempfile.TemporaryDirectory(prefix="meo-library-stage-") as directory:
        root = Path(directory)

        def run(command, env=None):
            result = subprocess.run([str(x) for x in command], cwd=root,
                                    capture_output=True, text=True, timeout=180, env=env)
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
        includes = [ROOT / "compiler" / "include", ROOT / "compiler" / "src", ROOT / "compiler" / "src" / "core", ROOT / "driver", ROOT / "runtime"]
        units = [ROOT / "compiler" / "src" / "core" / "compiler.c"]
        units += [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
        build(generator, [FIXTURES / "stdlib/packages/providers/library_stage_generate.c", *units], includes)
        run([generator])
        generated = root / "stage.c"
        text = generated.read_text(encoding="utf-8")
        shared_generated = root / "stage_shared.c"
        shared_generated.write_text(text, encoding="utf-8")
        # Instrument only generated staging sites and their dedicated destructor,
        # never unrelated runtime/provider allocations.
        text, sites = re.subn(r"(_owned = )malloc(\([^;\n]+\);)", r"\1stage_malloc\2", text)
        old = "static void meo_native_array_drop(void *slot) { free(*(void **)slot); }"
        if sites != 2 or text.count(old) != 1:
            raise RuntimeError(f"Unexpected staged array code: {sites} allocations, {text.count(old)} destructors")
        text = text.replace(old, old.replace("free(", "stage_free("))
        old = "void *grown = malloc(capacity * size);"
        if text.count(old) != 1:
            raise RuntimeError("Unexpected list allocation code")
        text = text.replace(old, "void *grown = direct_malloc(capacity * size);")
        old = "unsigned char *copy = length ? malloc(length) : NULL;"
        if text.count(old) != 1:
            raise RuntimeError("Unexpected library output buffer allocation")
        text = text.replace(old, "unsigned char *copy = length ? buffer_malloc(length) : NULL;")
        text, output_frees = re.subn(
            r"free\((call_state->staged_(?:buffer_\d+|text_result)\.data)\);",
            r"buffer_free(\1);", text)
        if output_frees < 2:
            raise RuntimeError("Missing staged buffer cleanup sites")
        text, array_allocations = re.subn(
            r"(call_state->array_copy_\d+ = )malloc\(", r"\1array_malloc(", text)
        if array_allocations < 3:
            raise RuntimeError(f"Expected array copyback staging sites, found {array_allocations}")
        text, array_frees = re.subn(
            r"free\((call_state->array_copy_\d+)\);", r"array_free(\1);", text)
        if array_frees != 2 * array_allocations:
            raise RuntimeError(
                f"Expected success and fallback cleanup per array stage, got {array_frees}/{array_allocations}")
        # Invalid char4 cannot normally be constructed by safe Meo. Inject it
        # at each nested output boundary to exercise validation and rollback.
        outer = "meo_t7374616765_m7374616765_s4f75746572"
        for variable, kind in (("staged_struct_result", 1), ("staged_struct_0", 2)):
            pattern = rf"({outer} {variable} = [^\n]+;\n)"
            text, count = re.subn(
                pattern, rf"\1            if (inject_kind == {kind}) "
                         rf"{variable}.innerValue.chValue = UINT32_C(0x110000);\n", text)
            if count != 1:
                raise RuntimeError(f"Unexpected nested output staging site: {variable} ({count})")
        pattern = (r"(MEO_LIBRARY_EXPORT int32_t meo_p5_stage_update_outer_array\("
                   r".*?\bpublic_value_0 = [^\n]+;\n)")
        text, count = re.subn(
            pattern, r"\1                        if (inject_kind == 3) "
                     r"public_value_0.innerValue.chValue = UINT32_C(0x110000);\n",
            text, flags=re.DOTALL)
        if count != 1:
            raise RuntimeError(f"Unexpected struct array staging site: {count}")
        generated.write_text(text, encoding="utf-8")
        probe = root / ("probe" + suffix)
        build(probe, [FIXTURES / "stdlib/packages/providers/library_stage_probe.c"], [root])
        for fail_at in (0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11):
            run([probe, fail_at])
        print("PASS library arrays and combined outputs: allocation failure cleanup")
        # Compile and execute the generated image itself at O2, not merely the
        # consumer.  Instrument both image and consumer in the sanitizer lane.
        if sys.platform.startswith("linux") or sys.platform == "darwin":
            clang = shutil.which("clang")
            if not clang:
                raise RuntimeError("Clang is required for the optimized shared-image regression")
            lanes = [("optimized", [])]
            if sys.platform.startswith("linux"):
                lanes.append(("asan-ubsan-lsan", ["-fsanitize=address,undefined",
                                                   "-fno-omit-frame-pointer"]))
            for label, flags in lanes:
                image = root / ("libstage-" + label + (".dylib" if sys.platform == "darwin" else ".so"))
                consumer = root / ("stage-" + label)
                run([clang, "-std=c11", "-O2", *flags, "-fPIC",
                     "-dynamiclib" if sys.platform == "darwin" else "-shared",
                     "-DMEO_LIBRARY_RUNTIME", "-o", image, shared_generated,
                     FIXTURES / "stdlib/packages/providers/library_stage_shared_provider.c", "-lm", "-pthread"])
                run([clang, "-std=c11", "-O2", *flags, "-I", root, "-o", consumer,
                     FIXTURES / "stdlib/packages/providers/library_stage_shared_consumer.c", image,
                     "-Wl,-rpath," + str(root)])
                sanitizer_env = None
                if label == "asan-ubsan-lsan":
                    sanitizer_env = dict(os.environ, ASAN_OPTIONS="detect_leaks=1:halt_on_error=1",
                                         UBSAN_OPTIONS="halt_on_error=1")
                run([consumer], env=sanitizer_env)
                print("PASS library struct shared image: " + label)


if __name__ == "__main__":
    main()
