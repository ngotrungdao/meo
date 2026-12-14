$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$runner = Join-Path $root 'tests\harness\run.ps1'

$output = @(& $runner -TestCase @('weak_returns', 'weak_returns_fault', 'weak_lifetime', 'unsafe_blocks', 'weak_returns'))
if (($output | Where-Object { $_ -like 'PASS weak_returns, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS weak_returns_fault, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS weak_lifetime, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS unsafe_blocks, including *' }).Count -ne 1 -or
    ($output | Where-Object { $_ -like 'PASS allocation accounting detects intentional leaks' }).Count -ne 1 -or
    $output.Count -ne 5) {
    throw "Focused test selection ran unexpected cases: $($output -join ', ')"
}
foreach ($selection in @(@('weak_returns', 'not_a_test'), @('not_a_test'), @(''))) {
    $failure = $null
    try {
        & $runner -TestCase $selection | Out-Null
    } catch {
        $failure = $_
    }
    if (!$failure -or $failure.ToString() -notmatch 'Unknown test case|TestCase must contain') {
        throw "Focused test selection did not reject invalid input: $($selection -join ', ')"
    }
}
$failure = $null
try {
    & $runner -TestCase @() | Out-Null
} catch {
    $failure = $_
}
if (!$failure -or $failure.ToString() -notmatch 'TestCase must contain') {
    throw 'Focused test selection did not reject an empty selection'
}

Write-Output 'PASS focused test selection'
