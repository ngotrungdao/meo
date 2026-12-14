$root = Split-Path -Parent $PSScriptRoot
$sema = Join-Path $root 'compiler\src\sema'

'sema.c', 'sema_classes.c', 'sema_expressions.c', 'sema_lookup.c',
    'sema_structs.c', 'sema_types.c' | ForEach-Object { Join-Path $sema $_ }
