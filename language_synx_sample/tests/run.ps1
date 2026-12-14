param([string[]]$TestCase)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
& (Join-Path $root 'tests\harness\run.ps1') @PSBoundParameters
