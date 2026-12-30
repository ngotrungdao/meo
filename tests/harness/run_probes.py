#!/usr/bin/env python3
"""Run runtime and compiler allocation-cleanup probes."""

import argparse
from pathlib import Path
import re
import shutil
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
FIXTURES = ROOT / "tests" / "fixtures"
sys.path.insert(0, str(FIXTURES))
sys.path.insert(0, str(ROOT / "scripts"))
from test_support import run_command
from compiler_sources import sources


COMPILER_GROUPS = (
    ("struct_class_field", "reject_cleanup_unterminated", "reject_struct_recursive", "reject_receiver_after_call"),
    ("generic_inferred_string_fault", "reject_generic_inference", "reject_generic_inference_conflict", "reject_generic_value_argument", "reject_generic_type_count"),
    ("nested_closures_fault", "reject_nested_closure_owner", "reject_nested_closure_local_owner"),
    ("bound_methods_fault", "reject_bound_method_mismatch", "reject_bound_method_weak_access", "reject_bound_method_private"),
    ("weak_returns_fault", "reject_weak_return_mismatch", "reject_weak_return_callable_mismatch", "reject_weak_return_override"),
    ("generic_pattern_cleanup", "reject_generic_inference", "reject_generic_type_count"),
    ("generic_contract_cleanup", "reject_generic_interface_generic_method"),
    ("generic_weak_fault", "reject_generic_object_value", "reject_generic_object_conflict"),
    ("generic_interface_compiler_cleanup", "reject_generic_interface_invariant", "reject_generic_interface_signature", "reject_generic_interface_constraint"),
    ("generic_interface_method_cleanup", "reject_generic_method_constraints", "reject_generic_method_type_pattern", "reject_generic_method_named_constraint", "reject_generic_method_type_argument"),
    ("generic_inheritance_compiler_cleanup", "reject_generic_inheritance_cycle", "reject_generic_inheritance_override", "reject_generic_inheritance_constraint"),
    ("abstract_generic_compiler_cleanup", "reject_abstract_generic_new", "reject_abstract_generic_missing_override", "reject_abstract_generic_bad_override"),
    ("generic_reference_cleanup", "reject_callable_generic_ambiguous", "reject_callable_generic_conflict",
     "reject_callable_generic_constraint", "reject_callable_generic_owner", "reject_callable_generic_wrong_outer",
     "reject_callable_generic_unresolved", "reject_callable_generic_precedence", "reject_callable_generic_named"),
    ("generic_inheritance_views_cleanup", "reject_view_ambiguous", "reject_view_conflict",
     "reject_view_constraints", "reject_view_signature"),
    ("generic_collection_messages_cleanup", "reject_nested_map_ownership", "reject_nested_set_ownership",
     "reject_endpoint_direction", "reject_endpoint_payload_conflict", "reject_endpoint_nested_payload",
     "reject_nested_set_unhashable"),
    ("generic_ownership_cleanup", "reject_generic_atomic_transitive", "reject_generic_finally_transitive",
     "reject_generic_resource_transitive", "reject_generic_resource_const",
     "reject_generic_resource_invalid_release", "reject_generic_resource_alias"),
    ("generic_lifecycle_cleanup", "reject_generic_inheritance_cycle", "reject_generic_struct_recursive",
     "reject_infer_nested_ambiguous"),
    ("generic_consolidation", "reject_generic_weak_index", "reject_generic_ordinary_priority"),
    ("generic_inference_pairs", "reject_infer_method_partial", "reject_infer_reference_partial",
     "reject_infer_named_conflict", "reject_infer_reference_conflict", "reject_infer_weak_null"),
    ("flow_resource_cleanup", "reject_generic_resource_transitive", "reject_generic_resource_const"),
    ("smart_views", "reject_smart_views_write",
     "reject_smart_views_scope",
     "reject_smart_views_wrong_tuple",
     "reject_smart_views_unsafe_access",
     "reject_smart_views_ambiguous"),
    ("smart_boolean", "reject_boolean_integer",
     "reject_boolean_nullable",
     "reject_boolean_postfix",
     "reject_boolean_or",
     "reject_boolean_and",
     "reject_boolean_join",
     "reject_boolean_escape",
     "reject_boolean_else"),
    ("nullable_promotion", "reject_promote_cleared",
     "reject_promote_branch",
     "reject_promote_loop",
     "reject_promote_catch",
     "reject_promote_fallback",
     "reject_promote_field"),
    ("nullable_managed_flow", "reject_promote_weak",
     "reject_promote_join",
     "reject_promote_wrong_arm",
     "reject_promote_nonnullable",
     "reject_promote_owner"),
    ("static_owner_write", "reject_static_visibility", "reject_static_private_write"),
    ("iteration_identity", "reject_iteration_identity", "reject_indexed_ambiguous"),
    ("indexed_basic", "reject_indexed_arity", "reject_indexed_atomic"),
    ("indexed_weak", "reject_indexed_cleanup", "reject_indexed_contract"),
    ("indexed_generic", "reject_indexed_element", "reject_indexed_implicit"),
    ("indexed_expiry", "reject_indexed_key", "reject_indexed_pointer"),
    ("indexed_managed", "reject_indexed_readonly", "reject_indexed_value"),
    ("indexed_weak", "reject_indexed_weak"),
    ("iterator_once", "reject_iterator_atomic_ctor", "reject_iterator_atomic_read"),
    ("iterator_control", "reject_iterator_copy_oom"),
    ("iterator_cancel", "reject_iterator_finally_ctor", "reject_iterator_finally_read"),
    ("iterator_resume", "reject_iterator_finally_advance"),
    ("iterator_fatal", "reject_iterator_atomic"),
    ("iterator_scope", "reject_iterator_borrow", "reject_iterator_resource"),
    ("iterator_lifetime", "reject_iterator_pair"),
    ("iterator_invalidation", "reject_iterator_type"),
    ("iterator_selection", "reject_iterator_void"),
    ("iterator_generic", "reject_iterator_generic_mismatch", "reject_iterator_generic_conflict"),
    ("iterator_generic_class", "reject_iterator_generic_absent", "reject_iterator_generic_ambiguous"),
    ("iterator_generic_weak", "reject_iterator_generic_test", "reject_iterator_generic_weak"),
    ("iterator_range", "reject_iterator_implicit", "reject_iterator_ctor"),
    ("iterator_snapshot", "reject_iterator_ambiguous", "reject_iterator_type"),
    ("iterator_weak", "reject_iterator_pointer", "reject_iterator_pair"),
    ("iterator_expiry", "reject_iterator_static", "reject_iterator_access"),
    ("iterator_handler", "reject_iterator_args", "reject_iterator_void"),
    ("iterator_unwind", "reject_iterator_advance", "reject_iterator_atomic"),
    ("iterator_managed", "reject_iterator_missing"),
    ("iteration_scopes", "reject_list_pair_iteration", "reject_map_pair_type"),
    ("iteration_enum_noalloc", "reject_iteration_enum"),
    ("iteration_resolution", "reject_iteration_nested", "reject_iteration_key",
     "reject_iteration_set", "reject_iteration_object", "reject_iteration_generic",
     "reject_iteration_enum", "reject_iteration_object_slot", "reject_iteration_native"),
    ("flow_consolidation", "reject_flow_join"),
    ("suspend_proofs", "reject_stability_receiver", "reject_stability_rebind"),
    ("capture_proofs", "reject_stability_closure", "reject_stability_task",
     "reject_stability_isolate", "reject_stability_weak"),
    ("typed_handlers", "reject_typed_handler_same", "reject_typed_handler_unknown",
     "reject_typed_handler_oom", "reject_typed_handler_rethrow"),
    ("cleanup_entries", "reject_typed_handler_interrupt", "reject_typed_handler_restore",
     "reject_typed_handler_nested", "reject_typed_handler_handler", "reject_typed_handler_secondary"),
    ("protected_flow", "reject_protected_committed", "reject_protected_partial",
     "reject_protected_before", "reject_protected_handler", "reject_protected_copy"),
    ("protected_exits", "reject_protected_cleanup", "reject_protected_nested",
     "reject_protected_back", "reject_protected_mixed"),
    ("nested_coverage", "reject_coverage_nullable", "reject_coverage_reset",
     "reject_coverage_call", "reject_coverage_partial"),
    ("pattern_flow", "reject_pattern_skip", "reject_pattern_nullable",
     "reject_pattern_sibling", "reject_pattern_stale"),
    ("pattern_exits", "reject_pattern_early", "reject_pattern_expression",
     "reject_pattern_conditional", "reject_pattern_scope"),
    ("loop_guards", "reject_loop_again", "reject_loop_switch",
     "reject_loop_cleanup", "reject_loop_exit"),
    ("loop_exits", "reject_loop_nested", "reject_loop_skip",
     "reject_loop_scope", "reject_loop_missing"),
    ("finally_jumps", "reject_loop_cascade"),
    ("branch_guards", "reject_guard_partial",
     "reject_guard_jump",
     "reject_guard_nullable",
     "reject_guard_nested"),
    ("branch_exits", "reject_guard_stale",
     "reject_guard_weak",
     "reject_guard_dead",
     "reject_guard_finally"),
    ("smart_casts", "reject_smart_after_assignment", "reject_smart_after_branch",
     "reject_smart_outside_if", "reject_smart_loop_assignment",
     "reject_smart_switch_assignment", "reject_smart_try_assignment"),
    ("generic_context_cleanup", "reject_infer_ctor_null", "reject_infer_ctor_conflict",
     "reject_infer_ctor_constraint", "reject_infer_nested_ambiguous", "reject_infer_nested_typed_conflict",
     "reject_infer_class_wrong_tuple", "reject_infer_weak_conflict"),
    ("generic_class_struct_cleanup", "reject_generic_struct_object_bound", "reject_generic_struct_embedded_owner",
     "reject_generic_struct_owned_list", "reject_generic_struct_managed_unmanaged", "reject_generic_class_hashable",
     "reject_generic_class_bad_storage", "reject_generic_class_nullable_integer", "reject_generic_struct_recursive_message"),
    ("generic_unified_cleanup", "reject_constraint_unrelated", "reject_constraint_dependent_family",
     "reject_constraint_dependent_base", "reject_constraint_unused_arity", "reject_constraint_dependent_nullable",
     "reject_constraint_unused_scalar", "reject_constraint_generic_bases", "reject_constraint_fixed_base",
     "reject_constraint_nested_family"),
    ("generic_constraint_compiler_cleanup", "reject_constraint_numeric_string", "reject_constraint_integer_float", "reject_constraint_unmanaged_struct", "reject_constraint_unmanaged_inferred"),
    ("generic_named_constraint_cleanup", "reject_named_constraint_base", "reject_named_constraint_interface", "reject_named_constraint_dependent", "reject_named_constraint_unused"),
    ("generic_multiple_constraint_cleanup", "reject_multiple_constraint_base", "reject_multiple_constraint_interface", "reject_multiple_constraint_managed", "reject_multiple_constraint_contradiction"),
    ("generic_hashable_cleanup", "reject_hashable_float", "reject_hashable_nested", "reject_hashable_late", "reject_hashable_recursive", "reject_hashable_conflict"),
    ("channel_generic_tokens", "reject_channel_static", "reject_channel_static_limits",
     "reject_channel_static_weak", "reject_endpoint_generic_message", "reject_endpoint_generic_result"),
    ("generic_weak_parameter_cleanup", "reject_generic_weak_parameter", "reject_generic_weak_invariant",
     "reject_generic_weak_owner"),
    ("generic_nested_cleanup", "reject_inferred_nested_conflict", "reject_inferred_ambiguous",
     "reject_inferred_nested_null"),
    ("modules/process/main", "modules/reject_runtime_alias/main", "modules/reject_decoder_method/main"),
    ("generic_message_cleanup", "reject_message_endpoint", "reject_message_weak",
     "reject_message_callable", "reject_message_proof", "reject_message_storage"),
)


def check_flow_depth(compiler, scratch):
    """Exercise joins and back edges independently of fixture size limits."""
    with tempfile.TemporaryDirectory(dir=scratch) as root:
        source = Path(root) / "deep.meo"
        command = [compiler, "--emit-c", source, "deep.c"]
        guard = 'if (v_x == null) { return "empty"; }'
        body = guard
        for _ in range(70):
            body = f"if (v_choose) {{ {body} }} else {{ {guard} }}"
        source.write_text("import std.console { print }; T copy<T : value>(T v_input) { return v_input; } "
                          "string check(string? v_x, bool v_choose) { " + body +
                          " return copy(v_x); } void main() { print(check(null, false)); }")
        status, text = run_command(command, root)
        if status:
            raise RuntimeError(f"Nested guard inference failed: {text}")

        # Reverse order propagates only one lost proof per loop iteration.
        for count in (8, 32, 64):
            lines = ["void main() {"]
            for i in range(count):
                lines.append(f"int64? v_x{i} = 1; if (v_x{i} == null) {{ return; }}")
            lines.append(f"while (true) {{ int64 v_copy = v_x{count - 1};")
            for i in reversed(range(1, count)):
                lines.append(f"if (v_x{i - 1} == null) {{ v_x{i} = null; }}")
            lines.append("v_x0 = null; } }")
            source.write_text("\n".join(lines))
            status, text = run_command(command, root)
            if not status or "expected non-null int64" not in text:
                raise RuntimeError(f"Loop lost an invalidation at depth {count}: {text}")
    print("PASS nested guard inference and loop convergence", flush=True)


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
        shutil.copyfile(FIXTURES / name, destination)
        created.append(destination)

    def checked(command, message, expected=None):
        status, text = run_command(command, scratch)
        if status or (expected is not None and text != expected):
            raise RuntimeError(f"{message} ({status}): {text}")
        return text

    def emit(source):
        checked([compiler, "--emit-c", FIXTURES / source, "program.c"], f"MEO compilation failed for {source}")

    def build(name, flags, source="probe.c", extra=()):
        exe = scratch / (name + ".exe")
        created.append(exe)
        checked([cc, "-Wl,--dynamicbase", *flags, "-o", exe, source, *extra], f"{name} build failed")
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
                     FIXTURES / "c_library_compiler_probe.c", ROOT / "compiler" / "src" / "core" / "compiler.c",
                     *units], "C library compiler probe build failed")
            checked([probe, FIXTURES / "c_exports.meo", generated, header,
                     library_scratch / "declarations.c", library_scratch / "symbols.txt"],
                    "C library generation failed")
            checked([cc, "-std=c99", "-shared", "-DMEO_LIBRARY_RUNTIME", "-DMEO_RUNTIME_VALIDATE",
                     "-o", library, generated], "C library build failed")
            linked = library_scratch / "linked.exe"
            checked([cc, "-std=c99", "-I", library_scratch, "-o", linked,
                     FIXTURES / "c_export_link_consumer.c", library], "C header consumer build failed")
            checked([linked], "C header consumer failed", "")
            consumer = library_scratch / "consumer.exe"
            checked([cc, "-std=c99", "-o", consumer, FIXTURES / "c_export_consumer.c"],
                    "C dynamic consumer build failed")
            output = checked([consumer, library], "C dynamic consumer failed")
            if "PASS C consumer: contexts, exports, exceptions and fatal cleanup" not in output:
                raise RuntimeError(f"C dynamic consumer returned unexpected output: {output}")
            allocation = library_scratch / "allocation.exe"
            checked([cc, "-std=c99", "-DMEO_RUNTIME_VALIDATE", "-I", library_scratch, "-o", allocation,
                     FIXTURES / "c_export_allocation_probe.c"], "C export allocation probe build failed")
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
        checked([compiler, "--emit-c", "--c-header", FIXTURES / "managed_class_copy.h",
                 FIXTURES / "managed_class_copy.meo", "program.c"], "Class copy probe generation failed")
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
        semantic = build("semantic-expression-probe", includes, FIXTURES / "semantic_expression_probe.c",
                         [ROOT / "compiler" / "src" / "core" / "compiler.c", *semantic_units])
        checked([semantic], "Expression inference without C generation failed", "")
        print("PASS semantic expression inference without C generation", flush=True)
        lifecycle = build("specialization-probe", includes, FIXTURES / "specialization_probe.c",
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
            root = ROOT / "tests" / "runtime" / "weak_returns" if index == 4 else FIXTURES
            text = checked([selected, *(root / (name + ".meo") for name in group)],
                           f"Compiler cleanup probe {group[0]} failed")
            if text:
                print(text, flush=True)
    finally:
        for path in reversed(created):
            if path.exists():
                path.unlink()


if __name__ == "__main__":
    main()
