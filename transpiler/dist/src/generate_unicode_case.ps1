param(
    [Parameter(Mandatory)]
    [string]$DataDirectory
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
& (Join-Path $root 'scripts\generate_unicode_case.ps1') -DataDirectory $DataDirectory
