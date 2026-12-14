$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'compiler_sources.py') frontend
if ($LASTEXITCODE -ne 0) { throw 'Could not list frontend compiler sources' }
