$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'compiler_sources.py') sema
if ($LASTEXITCODE -ne 0) { throw 'Could not list semantic compiler sources' }
