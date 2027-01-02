#!/usr/bin/env python3
"""Run runtime and compiler allocation-cleanup probes."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))
from tests import TESTS
from tests.support.paths import input_path

import argparse
import json
import re
import shutil
import sys
import tempfile


ROOT = TESTS.parent
FIXTURES = ROOT / "tests"

from tests.support.test_support import run_command
from compiler_sources import sources


COMPILER_GROUPS = json.loads(Path(__file__).with_name("cleanup_groups.json").read_text(encoding="utf8"))


def check_flow_depth(compiler, scratch):
    """Exercise joins and back edges independently of fixture size limits."""
    with tempfile.TemporaryDirectory(dir=scratch) as root:
        source = Path(root) / "deep.meo"
        command = [compiler, "--emit-c", source, "deep.c"]
        guard = 'if (xValue == null) { return "empty"; }'
        body = guard
        for _ in range(70):
            body = f"if (choose) {{ {body} }} else {{ {guard} }}"
        source.write_text("import std.console { print }; T duplicateItem<T : value>(T inputValue) { return inputValue; } "
                          "class Text { string valueData; } string check(weak Text xValue, bool choose) { " + body +
                          " return duplicateItem(xValue?.valueData ?? \"empty\"); } void main() { print(check(null, false)); }")
        status, text = run_command(command, root)
        if status:
            raise RuntimeError(f"Nested guard inference failed: {text}")

        # Reverse order propagates only one lost proof per loop iteration.
        for count in (8, 32, 64):
            lines = ["class Base {} class Child extends Base { int64 valueData; }",
                     "void main() { own Child owner = new Child();"]
            for i in range(count):
                lines.append(f"weak Base xValue{i} = &owner; if (!(xValue{i} is Child)) {{ return; }}")
            lines.append(f"while (true) {{ int64 copyValue = xValue{count - 1}?.valueData ?? 0;")
            for i in reversed(range(1, count)):
                lines.append(f"if (xValue{i - 1} == null) {{ xValue{i} = null; }}")
            lines.append("xValue0 = null; } }")
            source.write_text("\n".join(lines))
            status, text = run_command(command, root)
            if not status or "valueData" not in text or "field" not in text:
                raise RuntimeError(f"Loop lost an invalidation at depth {count}: {text}")
    print("PASS nested guard inference and loop convergence", flush=True)


def compiler_inputs(index):
    """Preserve the ordered positive and negative inputs shared by both hosts."""
    return [TESTS / name for name in COMPILER_GROUPS[index]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cc", type=Path, required=True)
    parser.add_argument("--scratch", type=Path, required=True)
    args = parser.parse_args()
    compiler, cc, scratch = args.compiler.resolve(), args.cc.resolve(), args.scratch.resolve()
    created = []

    def copy(name):
        destination = scratch / name
        shutil.copyfile(input_path(name), destination)
        created.append(destination)

    def checked(command, message, expected=None):
        status, text = run_command(command, scratch)
        if status or (expected is not None and text != expected):
            raise RuntimeError(f"{message} ({status}): {text}")
        return text

    def emit(source):
        checked([compiler, "--emit-c", input_path(source), "program.c"], f"MEO compilation failed for {source}")

    def build(name, flags, source=FIXTURES / "memory/allocations/providers/allocation_probe.c", extra=()):
        exe = scratch / (name + ".exe")
        created.append(exe)
        checked([cc, "-Wl,--dynamicbase", "-I", scratch, *flags, "-o", exe, source, *extra], f"{name} build failed")
        return exe

    try:
        check_flow_depth(compiler, scratch)
        with tempfile.TemporaryDirectory(prefix="c-library-", dir=scratch) as directory:
            library_scratch = Path(directory)
            probe = library_scratch / "compiler.exe"
            generated = library_scratch / "library.c"
            header = library_scratch / "generated.h"
            library = library_scratch / "exports.dll"
            includes = [ROOT / "compiler" / "include", ROOT / "compiler" / "src",
                        ROOT / "runtime"]
            flags = [value for path in includes for value in ("-I", path)]
            units = [path for group in ("core", "sema", "frontend", "codegen")
                     for path in sources(group)]
            checked([cc, "-std=c99", *flags, "-o", probe,
                     FIXTURES / "stdlib/packages/providers/c_library_compiler_probe.c", ROOT / "compiler" / "src" / "core" / "compiler.c",
                     *units], "C library compiler probe build failed")
            checked([probe, FIXTURES / "interop/export/runtime/c_exports.meo", generated, header,
                     library_scratch / "declarations.c", library_scratch / "symbols.txt"],
                    "C library generation failed")
            checked([cc, "-std=c99", "-shared", "-DMEO_LIBRARY_RUNTIME", "-DMEO_RUNTIME_VALIDATE",
                     "-o", library, generated], "C library build failed")
            linked = library_scratch / "linked.exe"
            checked([cc, "-std=c99", "-I", library_scratch, "-o", linked,
                     FIXTURES / "interop/export/providers/c_export_link_consumer.c", library], "C header consumer build failed")
            checked([linked], "C header consumer failed", "")
            consumer = library_scratch / "consumer.exe"
            checked([cc, "-std=c99", "-o", consumer, FIXTURES / "interop/export/providers/c_export_consumer.c"],
                    "C dynamic consumer build failed")
            output = checked([consumer, library], "C dynamic consumer failed")
            if "PASS C consumer: contexts, exports, exceptions and fatal cleanup" not in output:
                raise RuntimeError(f"C dynamic consumer returned unexpected output: {output}")
            allocation = library_scratch / "allocation.exe"
            checked([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", library_scratch, "-o", allocation,
                     FIXTURES / "interop/export/providers/c_export_allocation_probe.c"], "C export allocation probe build failed")
            checked([allocation], "C export allocation failure cleanup failed")
            print("PASS generated C header and DLL exports without main", flush=True)

        emit("embedded_lifetime.meo")
        copy("embedded_probe.h")
        probe = build("embedded-probe", ["-DEMBEDDED_PROBE"])
        checked([probe], "Embedded runtime probe failed", "")
        print("PASS list runtime cleanup, including clear and target expiration", flush=True)

        emit("value_maps.meo")
        copy("map_probe.h")
        probe = build("map-probe", ["-DMAP_PROBE"])
        text = checked([probe], "Map runtime probe failed")
        if not re.fullmatch(r"PASS 768 forced-collision map operations, \d+ entry allocation failures, and \d+ growth failures\nPASS 1024 forced-collision set operations and \d+ aliased set-operation allocation failures", text):
            raise RuntimeError(f"Map runtime probe failed: {text}")
        print(text, flush=True)
        print("PASS map collisions, ordered rehash, allocation rollback, and cleanup", flush=True)

        for source, header, name, define, message in (
            ("weak_sets.meo", "weak_set_probe.h", "weak-set-probe", "WEAK_SET_PROBE",
             "PASS weak set bounded churn and aliased union allocation rollback"),
            ("embedded_set_algebra.meo", "embedded_set_algebra_probe.h", "embedded-set-algebra-probe", "EMBEDDED_SET_ALGEBRA_PROBE",
             "PASS embedded set algebra allocation rollback and target expiration"),
            ("weak_key_map_probe.meo", "weak_key_map_probe.h", "weak-key-map-probe", "WEAK_KEY_MAP_PROBE",
             "PASS weak key map randomized lifetime model, bounded churn, and allocation rollback"),
        ):
            emit(source)
            copy(header)
            probe = build(name, ["-DMEO_RUNTIME_VALIDATE", "-D" + define])
            checked([probe], f"{name} failed", "")
            print(message, flush=True)
        copy("runtime_context_probe.c")
        for flags in ([], ["-DMEO_RUNTIME_VALIDATE"]):
            probe = build("runtime-context" + ("-validate" if flags else ""), flags, "runtime_context_probe.c")
            checked([probe], "Runtime context state probe failed", "")
        print("PASS independent runtime state and cleanup with allocation failures", flush=True)
        emit("static_members.meo")
        for flags in (["-DMEO_TEST_STATICS"], ["-DMEO_TEST_STATICS", "-DMEO_RUNTIME_VALIDATE"]):
            probe = build("static-context" + ("-validate" if len(flags) > 1 else ""), flags,
                          "runtime_context_probe.c")
            checked([probe], "Static context state probe failed", "")
        print("PASS independent class static state and cleanup", flush=True)
        for flags in (["-DMEO_LIBRARY_RUNTIME", "-DMEO_TEST_FATAL"],
                      ["-DMEO_LIBRARY_RUNTIME", "-DMEO_TEST_FATAL", "-DMEO_RUNTIME_VALIDATE"]):
            probe = build("fatal-context" + ("-validate" if len(flags) > 2 else ""), flags,
                          "runtime_context_probe.c")
            checked([probe], "Fatal context cleanup probe failed", "MEO object allocation failed")
        print("PASS fatal context cleanup and recovery boundary", flush=True)
        for flags in (["-DMEO_LIBRARY_RUNTIME", "-DMEO_TEST_LIFECYCLE"],
                      ["-DMEO_LIBRARY_RUNTIME", "-DMEO_TEST_LIFECYCLE", "-DMEO_RUNTIME_VALIDATE"]):
            probe = build("lifecycle" + ("-validate" if len(flags) > 2 else ""), flags,
                          "runtime_context_probe.c")
            checked([probe], "Runtime context lifecycle probe failed", "MEO object allocation failed")
        print("PASS runtime context lifecycle, exclusion and fatal recovery", flush=True)
        copy("runtime_context_threads_probe.c")
        for flags in (["-DMEO_LIBRARY_RUNTIME"], ["-DMEO_LIBRARY_RUNTIME", "-DMEO_RUNTIME_VALIDATE"]):
            probe = build("parallel-context" + ("-validate" if len(flags) > 1 else ""), flags,
                          "runtime_context_threads_probe.c")
            checked([probe], "Parallel runtime context probe failed", "")
        print("PASS parallel independent runtime contexts", flush=True)
        emit("weak_key_map_probe.meo")
        copy("deep_weak_cascade_probe.c")
        probe = build("deep-weak-cascade-probe", [], "deep_weak_cascade_probe.c")
        checked([probe], "Deep weak cascade probe failed", "")
        print("PASS deep weak cascade iterative cleanup and allocation accounting", flush=True)
        emit("weak_key_embedded_deep.meo")
        probe = build("deep-weak-embedded-language", ["-DLANGUAGE_CASCADE_PROBE"], "deep_weak_cascade_probe.c")
        checked([probe], "Deep embedded-map cascade failed", "true\ntrue")
        print("PASS deep weak-key embedded-map cascade and allocation accounting", flush=True)
        emit("embedded_identity_nested.meo")
        copy("embedded_identity_stress_probe.h")
        for name, flags in (
            ("embedded-identity-stress", ["-DEMBEDDED_IDENTITY_STRESS"]),
            ("embedded-identity-stress-validate", ["-DEMBEDDED_IDENTITY_STRESS", "-DMEO_RUNTIME_VALIDATE"]),
        ):
            probe = build(name, flags, "deep_weak_cascade_probe.c")
            checked([probe], f"{name} failed", "")
        print("PASS nested embedded identity churn and mixed weak/embedded cascades", flush=True)
        emit("dual_weak_probe.meo")
        copy("dual_weak_probe.h")
        probe = build("dual-weak-probe", ["-DMEO_RUNTIME_VALIDATE", "-DDUAL_WEAK_PROBE"])
        checked([probe], "Dual weak map runtime probe failed", "")
        print("PASS dual weak map bounded churn and allocation rollback", flush=True)
        checked([compiler, "--emit-c", "--c-header", FIXTURES / "language/classes/providers/managed_class_copy.h",
                 FIXTURES / "language/classes/providers/managed_class_copy.meo", "program.c"], "Class copy probe generation failed")
        copy("managed_class_copy.h")
        copy("managed_struct_probe.h")
        probe = build("managed-struct-probe", ["-DMANAGED_STRUCT_PROBE"])
        checked([probe], "Managed class copy probe failed", "")
        print("PASS managed class copy rollback preserves source across root and both string allocation failures", flush=True)

        copy("compiler_cleanup_probe.h")
        includes = []
        for path in ("compiler/include", "compiler/src", "driver", "runtime", "third_party/tomlc17"):
            includes.extend(["-I", ROOT.joinpath(*path.split("/"))])
        units = [path for group in ("core", "sema", "frontend", "codegen") for path in sources(group)]
        semantic_units = [path for group in ("core", "sema", "frontend") for path in sources(group)]
        semantic = build("semantic-expression-probe", includes, FIXTURES / "language/expressions/providers/semantic_expression_probe.c",
                         [ROOT / "compiler" / "src" / "core" / "compiler.c", *semantic_units])
        checked([semantic], "Expression inference without C generation failed", "")
        print("PASS semantic expression inference without C generation", flush=True)
        lifecycle = build("specialization-probe", includes, FIXTURES / "language/generics/providers/specialization_probe.c",
                          [ROOT / "compiler" / "src" / "core" / "compiler.c", *semantic_units])
        text = checked([lifecycle], "Specialization limit or recovery failed")
        if "generic specialization limit exceeded (1024)" not in text:
            raise RuntimeError(f"Missing specialization limit diagnostic: {text}")
        print("PASS specialization limits and recovery", flush=True)
        probe = build("compiler-probe", ["-DCOMPILER_PROBE", *includes], extra=units)
        contract = None
        for index, group in enumerate(COMPILER_GROUPS):
            if index == 6:
                contract = build("generic-contract-probe", ["-DCOMPILER_PROBE", "-DGENERIC_CONTRACT_PROBE", *includes], extra=units)
            selected = contract if index == 6 else probe
            text = checked([selected, *compiler_inputs(index)],
                           f"Compiler cleanup probe {group[0]} failed")
            if text:
                print(text, flush=True)
    finally:
        for path in reversed(created):
            if path.exists():
                path.unlink()


if __name__ == "__main__":
    main()
