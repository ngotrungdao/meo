param(
    [Parameter(Mandatory)]
    [string]$DataDirectory
)

$ErrorActionPreference = 'Stop'
& python -B (Join-Path $PSScriptRoot 'generate_unicode_case.py') $DataDirectory
if ($LASTEXITCODE -ne 0) {
    throw 'Unicode case generation failed'
}
