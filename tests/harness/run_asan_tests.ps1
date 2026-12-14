$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$fixtureRoot = Join-Path $root 'language_synx_sample\tests'
$weakLifetimeRoot = Join-Path $root 'tests\runtime\weak_lifetime'
$compiler = Join-Path $root 'transpiler/dist/executable/vo4c.exe'
$vswhere = 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'

if (!(Test-Path -LiteralPath $compiler)) {
    throw "VO4 compiler not found: $compiler. Build it with the TCC-backed build script first."
}
if (!(Test-Path -LiteralPath $vswhere)) {
    throw 'Visual Studio AddressSanitizer requires vswhere and the MSVC C++ x64 tools.'
}

$installation = & $vswhere -latest -products '*' `
    -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if ($LASTEXITCODE -ne 0 -or !$installation) {
    throw 'Visual Studio MSVC C++ x64 tools were not found.'
}

$developerCommand = Join-Path $installation 'Common7/Tools/VsDevCmd.bat'
if (!(Test-Path -LiteralPath $developerCommand)) {
    throw "Visual Studio developer command script not found: $developerCommand"
}

$scratch = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("vo4-asan-" + [guid]::NewGuid()))
$scratchPath = $scratch.FullName

function Invoke-Captured($path, $arguments) {
    $ErrorActionPreference = 'Continue'
    $output = & $path @arguments 2>&1
    return @{ Status = $LASTEXITCODE; Text = ($output -join "`n") }
}

function Invoke-DeveloperCommand($command) {
    $ErrorActionPreference = 'Continue'
    $output = & $env:ComSpec /d /c $command 2>&1
    return @{ Status = $LASTEXITCODE; Text = ($output -join "`n") }
}

function Build-AddressSanitized($source, $executable) {
    $command = 'call "' + $developerCommand + '" -arch=x64 -host_arch=x64 >nul && ' +
        'cl /nologo /std:c11 /fsanitize=address /Zi /Od /MD /DASAN_RUN /DVO4_RUNTIME_VALIDATE /Fe:"' +
        $executable + '" "' + $source + '"'
    $result = Invoke-DeveloperCommand $command
    if ($result.Status -ne 0) {
        throw "AddressSanitizer build failed for $source ($($result.Status)): $($result.Text)"
    }
}

function Invoke-AddressSanitized($executable, $argument = $null) {
    $argumentText = if ($argument) { ' ' + $argument } else { '' }
    $command = 'call "' + $developerCommand + '" -arch=x64 -host_arch=x64 >nul && "' +
        $executable + '"' + $argumentText
    return Invoke-DeveloperCommand $command
}

$previousEncoding = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new()
    Push-Location $scratchPath
    try {
        @'
#include <stdlib.h>
int main(void) {
    volatile int *value = (volatile int *)malloc(sizeof(*value));
    if (!value)
        return 2;
    *value = 7;
    free((void *)value);
    return *value;
}
'@ | Set-Content -LiteralPath 'asan-self-test.c' -Encoding Ascii

        Build-AddressSanitized (Join-Path $scratchPath 'asan-self-test.c') `
            (Join-Path $scratchPath 'asan-self-test.exe')
        $selfTest = Invoke-AddressSanitized (Join-Path $scratchPath 'asan-self-test.exe')
        if ($selfTest.Status -eq 0 -or !$selfTest.Text.Contains('AddressSanitizer: heap-use-after-free')) {
            throw "AddressSanitizer did not detect the intentional use-after-free ($($selfTest.Status)): $($selfTest.Text)"
        }
        Write-Output 'PASS AddressSanitizer detects intentional use-after-free'

        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'allocation_probe.c') -Destination 'probe.c'
        $cases = @(
            @{ Name = 'weak_lifetime'; FixtureRoot = $weakLifetimeRoot; Output = "10`n10`nnull`ntrue`n99`n10" },
            @{ Name = 'weak_reference_accounting'; FixtureRoot = $weakLifetimeRoot; Output = ((@('true') * 4) -join "`n") },
            @{ Name = 'embedded_lifetime'; Output = "true`n7`ntrue`n12`ntrue`ntrue`ntrue" },
            @{ Name = 'embedded_list'; Output = "41`ntrue`n42`ntrue`ntrue`ntrue" },
            @{ Name = 'memory_lifetime_randomized'; Output = "1`ntrue`n17`ntrue`n103`ntrue`n20261210`ntrue`n2147483646`ntrue" },
            @{ Name = 'weak_cleanup'; FixtureRoot = $weakLifetimeRoot; Output = "true`ntrue`n2`ntrue`n3`n0" },
            @{ Name = 'weak_maps'; Output = ((@('true') * 11) -join "`n") },
            @{ Name = 'embedded_maps'; Output = ((@('true') * 8) -join "`n") },
            @{ Name = 'exception_cleanup'; Output = "9`ntrue" },
            @{ Name = 'exception_finally'; Output = "normal body`nnormal finally`nreturn body`nreturn finally`n4`nexception finally" },
            @{ Name = 'managed_nested_collection_replacement'; Output = ((@('true') * 4) -join "`n") },
            @{ Name = 'switch_basic'; Output = "true`nsubject evaluated once`ntrue`ngreen`ntrue`ntrue`ntrue`ntrue`ntrue`ntrue`ntrue" }
        )

        foreach ($case in $cases) {
            $sourceRoot = if ($case.FixtureRoot) { $case.FixtureRoot } else { $fixtureRoot }
            $source = Join-Path $sourceRoot ($case.Name + '.vo4')
            $generated = Join-Path $scratchPath 'program.c'
            $executable = Join-Path $scratchPath ($case.Name + '.exe')
            $compile = Invoke-Captured $compiler @('--emit-c', $source, $generated)
            if ($compile.Status -ne 0) {
                throw "VO4 C generation failed for $($case.Name): $($compile.Text)"
            }

            Build-AddressSanitized (Join-Path $scratchPath 'probe.c') $executable
            $result = Invoke-AddressSanitized $executable
            $actual = $result.Text.TrimEnd("`r", "`n")
            if ($result.Status -ne 0 -or $actual -cne $case.Output) {
                throw "AddressSanitizer test failed for $($case.Name) ($($result.Status)): $($result.Text)"
            }
            Write-Output "PASS ASan $($case.Name)"
        }

        $generated = Join-Path $scratchPath 'program.c'
        $compile = Invoke-Captured $compiler @('--emit-c',
            (Join-Path $weakLifetimeRoot 'weak_reference_accounting.vo4'), $generated)
        if ($compile.Status -ne 0) {
            throw "VO4 C generation failed for weak-reference accounting probe: $($compile.Text)"
        }

        $accountingProbe = Join-Path $scratchPath 'weak-reference-accounting-probe.exe'
        $accountingProbeSource = Join-Path $scratchPath 'weak_reference_accounting_probe.c'
        Copy-Item -LiteralPath (Join-Path $weakLifetimeRoot 'weak_reference_accounting_probe.c') `
            -Destination $accountingProbeSource
        Build-AddressSanitized $accountingProbeSource $accountingProbe
        foreach ($mode in @('duplicate', 'overcount')) {
            $result = Invoke-AddressSanitized $accountingProbe $mode
            if ($result.Status -eq 0 -or
                !$result.Text.Contains('VO4 runtime invariant failed: weak reference count does not match live weak handles')) {
                throw "Weak-reference accounting self-test failed for $mode ($($result.Status)): $($result.Text)"
            }
            Write-Output "PASS weak-accounting checker detects $mode"
        }
    } finally {
        Pop-Location
    }
} finally {
    [Console]::OutputEncoding = $previousEncoding
    Remove-Item -LiteralPath $scratchPath -Recurse -Force
}
