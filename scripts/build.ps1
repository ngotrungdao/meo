$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'build.py')
if ($LASTEXITCODE -ne 0) {
    throw 'Vo4 compiler build failed'
}
