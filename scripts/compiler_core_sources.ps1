$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'compiler_sources.py') core
if ($LASTEXITCODE -ne 0) { throw 'Could not list core compiler sources' }
