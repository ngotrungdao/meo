$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'compiler_sources.py') codegen
if ($LASTEXITCODE -ne 0) { throw 'Could not list code generation sources' }
