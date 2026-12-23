#!/usr/bin/env python3
"""Compiler source lists shared by builds and compiler probes."""

import argparse
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
GROUPS = {
    "core": (
        "compiler_modules.c",
    ),
    "frontend": (
        "source.c", "lexer.c", "parser.c", "parser_constraints.c", "parser_declarations.c", "parser_enum.c",
        "parser_expressions.c", "parser_external.c", "parser_generic_validation.c", "parser_generics.c",
        "generic_instances.c",
        "parser_headers.c", "parser_names.c", "parser_statements.c", "parser_switch.c", "parser_types.c",
    ),
    "sema": (
        "sema.c", "sema_callable.c", "sema_capabilities.c", "sema_classes.c", "sema_expressions.c", "sema_flow.c", "sema_inference.c", "sema_iteration.c", "sema_lookup.c", "sema_paths.c", "sema_specialization.c", "sema_structs.c", "sema_types.c", "sema_validation.c",
    ),
    "codegen": (
        "emit_c.c", "emit_c_assignment.c",
        "emit_c_builtin_receiver.c", "emit_c_callable.c", "emit_c_class.c", "emit_c_closure.c",
        "emit_c_collections.c", "emit_c_construction.c", "emit_c_dispatch.c", "emit_c_exceptions.c",
        "emit_c_expressions.c", "emit_c_fields.c", "emit_c_functions.c",
        "emit_c_literals.c", "emit_c_list_stored.c", "emit_c_map.c", "emit_c_map_construction.c",
        "emit_c_map_operations.c", "emit_c_methods.c", "emit_c_names.c", "emit_c_operators.c",
        "emit_c_runtime.c", "emit_c_resource_flow.c", "emit_c_statements.c", "emit_c_statement_bindings.c",
        "emit_c_statement_control.c", "emit_c_statement_jumps.c", "emit_c_statics.c", "emit_c_static_cycles.c", "emit_c_strings.c",
        "emit_c_struct.c", "emit_c_suspension.c", "emit_c_switch.c", "emit_c_types.c", "emit_c_values.c",
    ),
}
COMPILER = ROOT / "compiler" / "src"
DIRECTORIES = {
    "core": COMPILER,
    "frontend": COMPILER / "frontend",
    "sema": COMPILER / "sema",
    "codegen": COMPILER / "codegen" / "c",
}


def sources(group):
    return [DIRECTORIES[group] / name for name in GROUPS[group]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("group", choices=GROUPS)
    arguments = parser.parse_args()
    for path in sources(arguments.group):
        print(path)


if __name__ == "__main__":
    main()
