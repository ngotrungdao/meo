$ErrorActionPreference = 'Stop'
$runner = Join-Path $PSScriptRoot 'run.ps1'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$directRunner = Join-Path $root 'tests\harness\run.ps1'

$output = @(& $runner -TestCase @('weak_returns', 'weak_returns_fault', 'weak_lifetime', 'unsafe_blocks', 'weak_returns'))
if (($output | Where-Object { $_ -like 'PASS weak_returns, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS weak_returns_fault, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS weak_lifetime, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS unsafe_blocks, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS allocation accounting detects intentional leaks' }).Count -ne 1 -or
    $output.Count -ne 5) {
    throw "Focused test selection ran unexpected cases: $($output -join ', ')"
}
$directOutput = @(& $directRunner -TestCase @('weak_returns', 'weak_returns_fault', 'weak_lifetime', 'unsafe_blocks'))
if (($directOutput -join "`n") -cne ($output -join "`n")) {
    throw "Direct and compatibility test runners differ: $($directOutput -join ', ')"
}

foreach ($entryPoint in @($runner, $directRunner)) {
    foreach ($selection in @(@('weak_returns', 'not_a_test'), @('not_a_test'), @(''))) {
        $failure = $null
        try {
            & $entryPoint -TestCase $selection | Out-Null
        } catch {
            $failure = $_
        }
        if (!$failure -or $failure.ToString() -notmatch 'Unknown test case|TestCase must contain') {
            throw "Focused test selection did not reject invalid input: $($selection -join ', ')"
        }
    }
    $failure = $null
    try {
        & $entryPoint -TestCase @() | Out-Null
    } catch {
        $failure = $_
    }
    if (!$failure -or $failure.ToString() -notmatch 'TestCase must contain') {
        throw 'Focused test selection did not reject an empty selection'
    }
}

Write-Output 'PASS focused test selection'
