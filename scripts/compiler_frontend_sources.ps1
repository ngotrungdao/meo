$root = Split-Path -Parent $PSScriptRoot
$frontend = Join-Path $root 'compiler\src\frontend'

'lexer.c', 'parser.c', 'parser_constraints.c', 'parser_declarations.c', 'parser_enum.c', 'parser_expressions.c',
    'parser_external.c', 'parser_generic_validation.c', 'parser_generics.c', 'parser_headers.c', 'parser_names.c',
    'parser_statements.c', 'parser_switch.c', 'parser_types.c' |
    ForEach-Object { Join-Path $frontend $_ }
