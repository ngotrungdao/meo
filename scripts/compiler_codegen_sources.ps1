$root = Split-Path -Parent $PSScriptRoot
$codegen = Join-Path $root 'compiler\src\codegen\c'

'emit_c.c', 'emit_c_assignment.c', 'emit_c_builtin.c', 'emit_c_callable.c', 'emit_c_class.c', 'emit_c_closure.c', 'emit_c_collections.c', 'emit_c_construction.c', 'emit_c_dispatch.c', 'emit_c_exceptions.c', 'emit_c_expressions.c',
    'emit_c_fields.c', 'emit_c_functions.c', 'emit_c_inference.c',
    'emit_c_literals.c', 'emit_c_map.c', 'emit_c_map_operations.c', 'emit_c_methods.c', 'emit_c_names.c', 'emit_c_operators.c', 'emit_c_runtime.c',
    'emit_c_statements.c', 'emit_c_statement_bindings.c', 'emit_c_statement_control.c', 'emit_c_statement_jumps.c',
    'emit_c_statics.c', 'emit_c_strings.c', 'emit_c_struct.c', 'emit_c_switch.c', 'emit_c_types.c', 'emit_c_values.c' |
    ForEach-Object { Join-Path $codegen $_ }
