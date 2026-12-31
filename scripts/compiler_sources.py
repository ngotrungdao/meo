#!/usr/bin/env python3
"""Compiler source lists shared by builds and compiler probes."""

import argparse
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
GROUPS = {
    "core": (
        "core/analysis.c", "core/compiler_modules.c",
    ),
    "frontend": (
        "source/source.c", "frontend/generic_instances.c", "frontend/lexer.c", "frontend/parser.c",
        "frontend/parser_constraints.c", "frontend/parser_declarations.c", "frontend/parser_enum.c",
        "frontend/parser_expressions.c", "frontend/parser_external.c",
        "frontend/parser_generic_validation.c", "frontend/parser_generics.c",
        "frontend/parser_headers.c", "frontend/parser_names.c", "frontend/parser_statements.c",
        "frontend/parser_switch.c", "frontend/parser_types.c",
    ),
    "sema": (
        "sema/sema.c", "sema/sema_callable.c", "sema/sema_capabilities.c", "sema/sema_classes.c",
        "sema/sema_expressions.c", "sema/sema_flow.c", "sema/sema_inference.c", "sema/sema_iteration.c",
        "sema/sema_lifetimes.c", "sema/sema_switch.c",
        "sema/sema_arguments.c", "sema/sema_collection_calls.c", "sema/sema_destinations.c", "sema/sema_replies.c",
        "sema/sema_finals.c", "sema/sema_paths.c", "sema/sema_specialization.c", "sema/sema_structs.c", "sema/sema_validation.c",
        "symbols/sema_lookup.c", "types/sema_types.c", "ownership/sema_resource_flow.c",
        "effects/sema_effects.c", "effects/sema_initialization.c", "effects/sema_program.c",
    ),
    "codegen": (
        "codegen/c/emit_c.c", "codegen/c/emit_c_class.c", "codegen/c/emit_c_debug.c", "codegen/c/emit_c_dispatch.c",
        "codegen/c/emit_c_library.c", "codegen/c/library_plan.c", "codegen/c/emit_c_names.c", "codegen/c/emit_c_reply.c", "codegen/c/emit_c_runtime.c",
        "codegen/c/emit_c_statics.c", "codegen/c/emit_c_struct.c", "codegen/c/emit_c_types.c",
        "lowering/emit_c_assignment.c", "lowering/emit_c_builtin_receiver.c",
        "lowering/emit_c_callable.c", "lowering/emit_c_closure.c", "lowering/emit_c_collections.c",
        "lowering/emit_c_construction.c", "lowering/emit_c_exceptions.c", "lowering/emit_c_expressions.c",
        "lowering/emit_c_fields.c", "lowering/emit_c_functions.c", "lowering/emit_c_list_stored.c",
        "lowering/emit_c_literals.c", "lowering/emit_c_map.c", "lowering/emit_c_map_construction.c",
        "lowering/emit_c_map_operations.c", "lowering/emit_c_methods.c", "lowering/emit_c_operators.c",
        "lowering/emit_c_statement_bindings.c", "lowering/emit_c_statement_control.c",
        "lowering/emit_c_statement_jumps.c", "lowering/emit_c_statements.c",
        "lowering/emit_c_strings.c", "lowering/emit_c_suspension.c", "lowering/emit_c_switch.c",
        "lowering/emit_c_values.c",
        "debug/debug_map.c", "debug/debug_map_writer.c", "debug/debug_map_reader.c",
    ),
}
COMPILER = ROOT / "compiler" / "src"


def sources(group):
    return [COMPILER / name for name in GROUPS[group]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=GROUPS)
    arguments = parser.parse_args()
    for path in sources(arguments.group):
        print(path)


if __name__ == "__main__":
    main()
