$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'run_asan_tests.py')
if ($LASTEXITCODE -ne 0) {
    throw 'AddressSanitizer tests failed'
}
