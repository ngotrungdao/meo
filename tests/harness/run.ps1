param([string[]]$TestCase)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false

$focused = $PSBoundParameters.ContainsKey('TestCase')
if ($focused -and (!$TestCase -or @($TestCase | Where-Object { [string]::IsNullOrWhiteSpace($_) }).Count)) {
    throw 'TestCase must contain at least one non-empty case name'
}

$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$fixtureRoot = Join-Path $root 'tests\fixtures'
$exampleRoot = Join-Path $root 'examples'
$weakReturnRoot = Join-Path $root 'tests\runtime\weak_returns'
$weakLifetimeRoot = Join-Path $root 'tests\runtime\weak_lifetime'
$weakReturnRejections = 'reject_weak_return_mismatch', 'reject_weak_return_callable_mismatch', 'reject_weak_return_override'
$compiler = Join-Path $root 'dist\vo4c.exe'
$tcc = Join-Path $root 'dist\tcc\tcc.exe'
$compilerSource = Join-Path $root 'compiler\src'
$sourceList = Join-Path $root 'scripts\compiler_sources.py'
$codegenUnits = @(& python -B $sourceList codegen)
if ($LASTEXITCODE) { throw 'Could not list code generation sources' }
$frontendUnits = @(& python -B $sourceList frontend)
if ($LASTEXITCODE) { throw 'Could not list frontend compiler sources' }
$semaUnits = @(& python -B $sourceList sema)
if ($LASTEXITCODE) { throw 'Could not list semantic compiler sources' }
$coreUnits = @(& python -B $sourceList core)
if ($LASTEXITCODE) { throw 'Could not list core compiler sources' }
$compilerIncludes = 'compiler\include', 'compiler\src', 'compiler\src\driver', 'compiler\runtime', 'third_party\tomlc17' |
    ForEach-Object { '-I'; Join-Path $root $_ }
$scratch = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("vo4-tests-" + [guid]::NewGuid()))
$scratchPath = $scratch.FullName
$probeFiles = @()

function Invoke-Captured($path, $arguments) {
    # Windows PowerShell 5.1 represents redirected native stderr as error records.
    $ErrorActionPreference = 'Continue'
    $output = & $path @arguments 2>&1
    return @{ Status = $LASTEXITCODE; Text = ($output -join "`n") }
}

function Invoke-CheckedProgram($path, $arguments, $expectedStatus, $expectedText, [switch]$Unordered) {
    $result = Invoke-Captured $path $arguments
    $actual = $result.Text
    if ($Unordered) {
        $actual = ($actual -split "`n" | Sort-Object) -join "`n"
        $expectedText = ($expectedText -split "`n" | Sort-Object) -join "`n"
    }
    if ($result.Status -ne $expectedStatus -or $actual -cne $expectedText) {
        throw "Unexpected status or output for $path ($($result.Status)): $($result.Text)"
    }
}

$previousEncoding = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = [Text.UTF8Encoding]::new()
    Push-Location $scratchPath
    try {
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'allocation_probe.c') -Destination 'probe.c'
        $probeFiles += 'allocation-accounting-probe.exe'
        & $tcc '-Wl,--dynamicbase' '-DALLOCATION_PROBE_SELF_TEST' -o allocation-accounting-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Allocation accounting probe build failed' }
        Invoke-CheckedProgram '.\allocation-accounting-probe.exe' @() 0 ''
        $leakCheck = Invoke-Captured '.\allocation-accounting-probe.exe' @('leak')
        if ($leakCheck.Status -ne 98 -or
            !$leakCheck.Text.Contains('live allocation at exit: 7 bytes') -or
            !$leakCheck.Text.Contains('1 blocks, 7 bytes live')) {
            throw "Allocation accounting probe did not detect the intentional leak: $($leakCheck.Text)"
        }
        Write-Output 'PASS allocation accounting detects intentional leaks'
        if (!$focused) {
            $manifestProbe = Join-Path $scratchPath 'package-manifest-probe.exe'
            $probeFiles += 'package-manifest-probe.exe'
            & $tcc '-std=c99' @compilerIncludes -o $manifestProbe `
                (Join-Path $fixtureRoot 'package_manifest_probe.c') `
                (Join-Path $compilerSource 'driver\package_manifest.c') `
                (Join-Path $root 'third_party\tomlc17\tomlc17.c')
            if ($LASTEXITCODE) { throw 'Package manifest probe build failed' }
            $manifestResult = Invoke-Captured $manifestProbe @()
            if ($manifestResult.Status -ne 0 -or !$manifestResult.Text.Contains('PASS package manifest schema')) {
                throw "Package manifest probe failed: $($manifestResult.Text)"
            }
            Write-Output 'PASS package manifest schema'
            $scopeUnits = @((Join-Path $compilerSource 'compiler.c')) + $coreUnits + $semaUnits + $frontendUnits + $codegenUnits
            $probeFiles += 'package-scope-probe.exe', 'package-scope.exe', 'package-scope.c'
            & $tcc '-std=c99' @compilerIncludes -o package-scope-probe.exe (Join-Path $fixtureRoot 'package_scope_probe.c') @scopeUnits
            if ($LASTEXITCODE) { throw 'Package scope probe build failed' }
            Invoke-CheckedProgram '.\package-scope-probe.exe' @('package-scope.c') 0 ''
            & $tcc '-std=c99' -o package-scope.exe package-scope.c
            if ($LASTEXITCODE) { throw 'Package scoped program build failed' }
            Invoke-CheckedProgram '.\package-scope.exe' @() 0 '42'
            $missingScope = Invoke-Captured '.\package-scope-probe.exe' @('package-scope.c', 'missing')
            if ($missingScope.Status -ne 1 -or !$missingScope.Text.Contains("could not resolve module 'b'")) {
                throw "Package scope rejection failed: $($missingScope.Text)"
            }
            Write-Output 'PASS package-scoped module identities'
            $probeFiles += 'generic-pattern-probe.exe'
            & $tcc '-std=c99' @compilerIncludes -o generic-pattern-probe.exe (Join-Path $fixtureRoot 'generic_pattern_probe.c') @scopeUnits
            if ($LASTEXITCODE) { throw 'Generic type pattern probe build failed' }
            Invoke-CheckedProgram '.\generic-pattern-probe.exe' @() 0 ''
            Write-Output 'PASS generic type patterns'
            & (Join-Path $fixtureRoot 'package_build_tests.ps1') -Compiler $compiler
            & python -B (Join-Path $fixtureRoot 'weak_collection_switch_tests.py') --compiler $compiler
            if ($LASTEXITCODE) { throw 'Weak collection switch tests failed' }
            $probeFiles += 'weak-collection-switch-probe.exe', 'switch-probe-output.c', 'switch-probe-declarations.txt', 'switch-probe-symbols.txt'
            & $tcc '-std=c99' @compilerIncludes -o weak-collection-switch-probe.exe (Join-Path $fixtureRoot 'weak_collection_switch_probe.c') @scopeUnits
            if ($LASTEXITCODE) { throw 'Weak collection switch probe build failed' }
            $switchProbe = Invoke-Captured '.\weak-collection-switch-probe.exe' @()
            if ($switchProbe.Status -ne 0) { throw "Weak collection switch API probe failed: $($switchProbe.Text)" }
            Write-Output 'PASS weak collection switch API resets'
            & python -B (Join-Path $fixtureRoot 'external_declaration_tests.py') --compiler $compiler
            if ($LASTEXITCODE) { throw 'External declaration tests failed' }
            & python -B (Join-Path $fixtureRoot 'native_header_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Native header tests failed' }
            & (Join-Path $fixtureRoot 'native_library_tests.ps1') -Compiler $compiler -Tcc $tcc
            & python -B (Join-Path $fixtureRoot 'native_pointer_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Native pointer tests failed' }
            & python -B (Join-Path $fixtureRoot 'native_buffer_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Native buffer tests failed' }
            & python -B (Join-Path $fixtureRoot 'native_integer_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Native integer tests failed' }
            & python -B (Join-Path $fixtureRoot 'native_resource_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Native resource tests failed' }
            & python -B (Join-Path $fixtureRoot 'native_string_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Native string tests failed' }
            & python -B (Join-Path $fixtureRoot 'utf8_streaming_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'UTF-8 streaming tests failed' }
            & python -B (Join-Path $fixtureRoot 'flags_tests.py') --compiler $compiler
            if ($LASTEXITCODE) { throw 'Flags tests failed' }
            & python -B (Join-Path $fixtureRoot 'filesystem_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Filesystem read tests failed' }
            & python -B (Join-Path $fixtureRoot 'console_input_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Console input tests failed' }
            & python -B (Join-Path $fixtureRoot 'process_arguments_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Process arguments tests failed' }
            & python -B (Join-Path $fixtureRoot 'cli_status_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'CLI status tests failed' }
            & $compiler '--emit-c' (Join-Path $fixtureRoot 'numeric_conversions.vo4') 'program.c'
            if ($LASTEXITCODE) { throw 'Numeric conversion probe emission failed' }
            $probeFiles += 'numeric-conversion-probe.exe'
            & $tcc '-std=c99' '-I' $scratchPath '-o' 'numeric-conversion-probe.exe' `
                (Join-Path $fixtureRoot 'numeric_conversion_probe.c')
            if ($LASTEXITCODE) { throw 'Numeric conversion probe build failed' }
            Invoke-CheckedProgram (Join-Path $scratchPath 'numeric-conversion-probe.exe') @() 0 `
                'PASS numeric conversion boundaries and rounding modes'
            Write-Output 'PASS numeric conversion boundaries and rounding modes'
            $localeProbe = Invoke-Captured (Join-Path $scratchPath 'numeric-conversion-probe.exe') @('locale')
            if ($localeProbe.Status -ne 0 -or $localeProbe.Text -cnotin @(
                    'PASS numeric conversion boundaries and rounding modes', 'SKIP comma-decimal locale unavailable')) {
                throw "Numeric conversion locale probe failed: $($localeProbe.Text)"
            }
            if ($localeProbe.Text -like 'SKIP*') { Write-Output $localeProbe.Text }
            else { Write-Output 'PASS locale-independent float formatting and parsing' }
            & python -B (Join-Path $fixtureRoot 'filesystem_write_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Filesystem write tests failed' }
            & python -B (Join-Path $fixtureRoot 'filesystem_save_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Filesystem save tests failed' }
            & python -B (Join-Path $fixtureRoot 'filesystem_mutation_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Filesystem mutation tests failed' }
            & python -B (Join-Path $fixtureRoot 'filesystem_directory_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Filesystem directory tests failed' }
            & python -B (Join-Path $fixtureRoot 'filesystem_removal_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Filesystem removal tests failed' }
            & python -B (Join-Path $fixtureRoot 'generic_package_tests.py') --compiler $compiler
            if ($LASTEXITCODE) { throw 'Generic package tests failed' }
            & python -B (Join-Path $fixtureRoot 'example_tests.py') --compiler $compiler --tcc $tcc
            if ($LASTEXITCODE) { throw 'Example tests failed' }
            & python -B (Join-Path $fixtureRoot 'test_selection_tests.py')
            if ($LASTEXITCODE) { throw 'Focused selection tests failed' }
            & python -B (Join-Path $fixtureRoot 'test_generate_unicode_case.py')
            if ($LASTEXITCODE) { throw 'Python Unicode generator tests failed' }
            Write-Output 'PASS Python Unicode generator tests'
            & python -B (Join-Path $fixtureRoot 'test_build_tinycc.py')
            if ($LASTEXITCODE) { throw 'TinyCC builder tests failed' }
            Write-Output 'PASS TinyCC builder tests'
        }
        $cases = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'runtime_cases.json') -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($focused) {
            $unknown = @($TestCase | Where-Object { $_ -notin $cases.Name })
            if ($unknown.Count) {
                throw "Unknown test case(s): $($unknown -join ', ')"
            }
            $cases = @($cases | Where-Object { $_.Name -in $TestCase })
        }
        $runtimeArgs = @('--compiler', $compiler, '--tcc', $tcc, '--scratch', $scratchPath)
        if ($focused) { $runtimeArgs += @('--test-case') + $TestCase }
        & python -B (Join-Path $PSScriptRoot 'run_runtime_cases.py') @runtimeArgs
        if ($LASTEXITCODE) { throw 'Runtime case tests failed' }

        if ($focused) { return }

        & python -B (Join-Path $PSScriptRoot 'run_probes.py') --compiler $compiler --tcc $tcc --scratch $scratchPath
        if ($LASTEXITCODE) { throw 'Runtime and compiler cleanup probes failed' }

        & python -B (Join-Path $PSScriptRoot 'run_rejection_tests.py') --compiler $compiler --scratch $scratchPath
        if ($LASTEXITCODE) { throw 'Compiler rejection tests failed' }
    } finally {
        Pop-Location
    }
} finally {
    [Console]::OutputEncoding = $previousEncoding
    # Remove only the files this script creates inside its unique temporary directory.
    foreach ($name in @('probe.c', 'program.c', 'rejected.c', 'embedded_probe.h',
        'map_probe.h', 'weak_set_probe.h', 'embedded_set_algebra_probe.h', 'weak_key_map_probe.h', 'dual_weak_probe.h', 'managed_struct_probe.h', 'collection_replacement_probe.h', 'compiler_cleanup_probe.h', 'embedded_identity_stress_probe.h', 'compiler-output.c', 'compiler-diagnostics.txt') + $probeFiles) {
        $artifact = Join-Path $scratchPath $name
        if (Test-Path -LiteralPath $artifact) { Remove-Item -LiteralPath $artifact }
    }
    Remove-Item -LiteralPath $scratchPath
}
