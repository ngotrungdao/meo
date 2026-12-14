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
$codegenUnits = @(& (Join-Path $root 'scripts\compiler_codegen_sources.ps1'))
$frontendUnits = @(& (Join-Path $root 'scripts\compiler_frontend_sources.ps1'))
$semaUnits = @(& (Join-Path $root 'scripts\compiler_sema_sources.ps1'))
$coreUnits = @(& (Join-Path $root 'scripts\compiler_core_sources.ps1'))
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
            & (Join-Path $fixtureRoot 'weak_collection_switch_tests.ps1') -Compiler $compiler
            $probeFiles += 'weak-collection-switch-probe.exe', 'switch-probe-output.c', 'switch-probe-declarations.txt', 'switch-probe-symbols.txt'
            & $tcc '-std=c99' @compilerIncludes -o weak-collection-switch-probe.exe (Join-Path $fixtureRoot 'weak_collection_switch_probe.c') @scopeUnits
            if ($LASTEXITCODE) { throw 'Weak collection switch probe build failed' }
            $switchProbe = Invoke-Captured '.\weak-collection-switch-probe.exe' @()
            if ($switchProbe.Status -ne 0) { throw "Weak collection switch API probe failed: $($switchProbe.Text)" }
            Write-Output 'PASS weak collection switch API resets'
            & (Join-Path $fixtureRoot 'external_declaration_tests.ps1') -Compiler $compiler
            & (Join-Path $fixtureRoot 'native_header_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'native_library_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'native_pointer_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'native_buffer_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'native_integer_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'native_resource_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'native_string_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'utf8_streaming_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'flags_tests.ps1') -Compiler $compiler
            & (Join-Path $fixtureRoot 'filesystem_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'console_input_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'process_arguments_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'cli_status_tests.ps1') -Compiler $compiler -Tcc $tcc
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
            & (Join-Path $fixtureRoot 'filesystem_write_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'filesystem_save_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'filesystem_mutation_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'filesystem_directory_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'filesystem_removal_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'generic_method_package_tests.ps1') -Compiler $compiler
            & (Join-Path $fixtureRoot 'generic_interface_package_tests.ps1') -Compiler $compiler
            & (Join-Path $fixtureRoot 'generic_inheritance_package_tests.ps1') -Compiler $compiler
            & (Join-Path $fixtureRoot 'example_tests.ps1') -Compiler $compiler -Tcc $tcc
            & (Join-Path $fixtureRoot 'test_selection_tests.ps1')
            & (Join-Path $fixtureRoot 'unicode_generator_tests.ps1')
            & python -B (Join-Path $fixtureRoot 'test_generate_unicode_case.py')
            if ($LASTEXITCODE) { throw 'Python Unicode generator tests failed' }
            Write-Output 'PASS Python Unicode generator tests'
            & python -B (Join-Path $fixtureRoot 'test_build_tinycc.py')
            if ($LASTEXITCODE) { throw 'TinyCC builder tests failed' }
            Write-Output 'PASS TinyCC builder tests'
        }
        $cases = @(
            @{ Name = 'unsafe_blocks'; Status = 0; Output = "true`ntrue`n42`ntrue`n2"; RuntimeValidation = $true },
            @{ Name = 'enums_basic'; Status = 0; Output = "true`ntrue`ntrue`ntrue`ntrue`ntrue`ntrue`ntrue`n3`n3`ntrue`ntrue`nReady`n8`n42`ntrue`ntrue`ncaught conversion`ntrue" },
            @{ Name = 'flags_basic'; Status = 0; Output = ((@('true') * 4 + @('11','12') + @('true') * 17 + @('invalid','true')) -join "`n") },
            @{ Name = 'enums_exception'; Status = 0; Output = 'true' },
            @{ Name = 'switch_basic'; Status = 0; Output = "true`nsubject evaluated once`ntrue`ngreen`ntrue`ntrue`ntrue`ntrue`ntrue`ntrue`ntrue" },
            @{ Name = 'object_casts'; Status = 0; Output = ((@('true') * 15 + @('mismatch','null') + @('true') * 2 + @('index') + @('true') * 2 + @('expired') + @('true') * 6) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'object_type_tests'; Status = 0; Output = ((@('true') * 10 + @('index','true','false') + @('true') * 5) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'object_type_test_noalloc'; Status = 0; Output = "true`ntrue"; NoAllocations = $true; RuntimeValidation = $true },
            @{ Name = 'smart_casts'; Status = 0; Output = "dog`ndog`ndog`ndog`ndog`ndog`nother`ndog`ndog`ndog`ntrue`ntrue`nexpired`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'switch_nested'; Status = 0; Output = "order:42`nchanged`nhome" },
            @{ Name = 'exception_basic'; Status = 0; Output = "7`nproblem`nfinally" },
            @{ Name = 'exception_catch_all'; Status = 0; Output = 'universal catch' },
            @{ Name = 'exception_cleanup'; Status = 0; Output = "9`ntrue" },
            @{ Name = 'exception_finally'; Status = 0; Output = "normal body`nnormal finally`nreturn body`nreturn finally`n4`nexception finally" },
            @{ Name = 'exception_finally_managed_return'; Status = 0; Output = "return finally`nreturned" },
            @{ Name = 'exception_finally_throw'; Status = 0; Output = "VO4 secondary exception in finally: Failure`n1"; Unordered = $true },
            @{ Name = 'exception_nested_finally'; Status = 0; Output = "inner finally`n15`nouter finally" },
            @{ Name = 'exception_rethrow'; Status = 0; Output = '12' },
            @{ Name = 'callable_values'; Status = 0; Output = "42`n42`n30`n30`n-1`n11`n-1`n12"; RuntimeValidation = $true },
            @{ Name = 'nested_closures'; Status = 0; Output = ((@('true') * 15) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'nested_closures_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'bound_methods'; Status = 0; Output = ((@('true') * 28) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'bound_methods_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'weak_returns'; FixtureRoot = $weakReturnRoot; Status = 0; Output = ((@('true') * 23) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'weak_returns_fault'; FixtureRoot = $weakReturnRoot; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'weak_return_modules'; FixtureRoot = $weakReturnRoot; Sources = @('modules\weak_return_app\main.vo4'); Status = 0; Output = ((@('true') * 4) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'static_members'; Status = 0; Output = "root`nroot!`n41`n41`n2`n1`ntrue`ntrue"; RuntimeValidation = $true },
            @{ Name = 'static_collections'; Status = 0; Output = ((@('true') * 26) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'static_collection_relationships'; Status = 0; Output = ((@('true') * 19) -join "`n"); AllocationLimit = 512; RuntimeValidation = $true },
            @{ Name = 'static_collection_relationships_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'static_collections_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 64; RuntimeValidation = $true },
            @{ Name = 'generic_static_collection_ownership'; Status = 0; Output = ((@('true') * 17) -join "`n"); AllocationLimit = 512; RuntimeValidation = $true },
            @{ Name = 'generic_static_collections_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'generic_collection_parameters'; Status = 0; Output = ((@('true') * 15) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'nullable_collection_keys'; Status = 0; Output = ((@('true') * 26) -join "`n"); AllocationLimit = 512; RuntimeValidation = $true },
            @{ Name = 'nullable_structs'; Status = 0; Output = ((@('true') * 18) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_callable'; Status = 0; Output = "true`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'generic_callable_aliases'; Status = 0; Output = ((@('true') * 13) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'generic_callable_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_weak_callable'; Status = 0; Output = ((@('true') * 9) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_generic'; Status = 0; Output = ((@('true') * 5) -join "`n"); RuntimeValidation = $true },
            @{ Name = 'nullable_struct_forward'; Status = 0; Output = "true`ntrue"; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_switch'; Status = 0; Output = ((@('true') * 4) -join "`n"); RuntimeValidation = $true },
            @{ Name = 'nullable_struct_nested_switch'; Status = 0; Output = ((@('true') * 10) -join "`n"); AllocationLimit = 512; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_static_collections'; Status = 0; Output = ((@('true') * 9) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'nullable_collection_keys_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'nullable_map_duplicate'; Status = 1; Output = 'VO4 duplicate map key'; SweepFaults = $true; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'generic_hashable_nullable'; Status = 0; Output = 'true'; RuntimeValidation = $true },
            @{ Name = 'generic_hashable_nullable_enum'; Status = 0; Output = 'true'; RuntimeValidation = $true },
            @{ Name = 'generic_hashable_nullable_struct'; Status = 0; Output = 'true'; RuntimeValidation = $true },
            @{ Name = 'static_collection_modules'; Sources = @('static_collection_modules\app\main.vo4'); Status = 0; Output = ((@('true') * 3) -join "`n"); AllocationLimit = 64; RuntimeValidation = $true },
            @{ Name = 'static_initializer_cycle'; Status = 1; Output = 'VO4 static property initialization cycle: Registry.s_root' },
            @{ Name = 'static_initializer_failure'; Status = 1; Output = "13`nVO4 static property initialization previously failed: Registry.s_root"; Unordered = $true },
            @{ Name = 'weak_lifetime'; FixtureRoot = $weakLifetimeRoot; Status = 0; Output = "10`n10`nnull`ntrue`n99`n10" },
            @{ Name = 'weak_reference_accounting'; FixtureRoot = $weakLifetimeRoot; Status = 0; Output = ((@('true') * 4) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'weak_scope_release'; FixtureRoot = $weakLifetimeRoot; Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 2 },
            @{ Name = 'weak_scope_live_owner'; FixtureRoot = $weakLifetimeRoot; Status = 0; Output = "42`n42`n42"; OnlyOwnerBeforeWeakAfter = 2 },
            @{ Name = 'weak_cleanup'; FixtureRoot = $weakLifetimeRoot; Status = 0; Output = "true`ntrue`n2`ntrue`n3`n0" },
            @{ Name = 'strong_scope_cleanup'; Status = 0; Output = ((@('true') * 17) -join "`n"); EmptyBeforeCallocAfter = 37 },
            @{ Name = 'embedded_lifetime'; Status = 0; Output = "true`n7`ntrue`n12`ntrue`ntrue`ntrue" },
            @{ Name = 'embedded_list'; Status = 0; Output = "41`ntrue`n42`ntrue`ntrue`ntrue" },
            @{ Name = 'memory_lifetime_randomized'; Status = 0; Output = "1`ntrue`n17`ntrue`n103`ntrue`n20261210`ntrue`n2147483646`ntrue"; AllocationLimit = 4096 },
            @{ Name = 'list_iteration'; Status = 0; Output = "5`n7`n5`n7`ntrue`n5`ntrue" },
            @{ Name = 'list_iteration_mutation'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_iteration_append'; Status = 1; Output = "1`nVO4 cannot structurally modify a list during iteration"; Unordered = $true },
            @{ Name = 'value_lists'; Status = 0; Output = "9`n7`n9`n9`nmissing`nnone`nentry:7`nentry:7`nname:1`nchanged:2`nexpired`nexpired" },
            @{ Name = 'list_join'; Status = 0; Output = ((@('true') * 15) -join "`n") },
            @{ Name = 'list_clear'; Status = 0; Output = ((@('true') * 11) -join "`n") },
            @{ Name = 'list_clear_value_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_clear_weak_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_clear_embedded_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_insert'; Status = 0; Output = ((@('true') * 7) -join "`n") },
            @{ Name = 'list_insert_bounds'; Status = 1; Output = 'VO4 list index out of bounds' },
            @{ Name = 'list_insert_revalidate'; Status = 1; Output = 'VO4 list index out of bounds' },
            @{ Name = 'list_insert_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'embedded_list_insert'; Status = 0; Output = ((@('true') * 7) -join "`n") },
            @{ Name = 'embedded_list_insert_bounds'; Status = 1; Output = 'VO4 list index out of bounds' },
            @{ Name = 'embedded_list_insert_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'embedded_list_insert_commit_fault'; Status = 1; Output = "staged:value:child`nVO4 list index out of bounds"; Unordered = $true },
            @{ Name = 'list_replace'; Status = 0; Output = ((@('true') * 8) -join "`n") },
            @{ Name = 'list_replace_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_replace_commit_fault'; Status = 1; Output = "child:allocated`nVO4 list index out of bounds"; Unordered = $true },
            @{ Name = 'list_replace_bounds'; Status = 1; Output = 'VO4 list index out of bounds' },
            @{ Name = 'list_reserve'; Status = 0; Output = ((@('true') * 13) -join "`n") },
            @{ Name = 'list_reserve_negative'; Status = 1; Output = 'VO4 list limit exceeded' },
            @{ Name = 'list_reserve_overflow'; Status = 1; Output = 'VO4 list limit exceeded' },
            @{ Name = 'list_search'; Status = 0; Output = ((@('true') * 15) -join "`n") },
            @{ Name = 'list_identity_search'; Status = 0; Output = ((@('true') * 14) -join "`n") },
            @{ Name = 'list_remove'; Status = 0; Output = ((@('true') * 15) -join "`n") },
            @{ Name = 'list_remove_value_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_remove_weak_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_remove_embedded_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_last_index'; Status = 0; Output = ((@('true') * 12) -join "`n") },
            @{ Name = 'list_remove_all'; Status = 0; Output = ((@('true') * 14) -join "`n") },
            @{ Name = 'list_remove_all_value_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_remove_all_weak_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_remove_all_embedded_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration' },
            @{ Name = 'list_stress_shared_targets'; Status = 0; Output = ((@('true') * 8) -join "`n") },
            @{ Name = 'list_stress_value_aliases'; Status = 0; Output = ((@('true') * 6) -join "`n") },
            @{ Name = 'list_stress_nested_owners'; Status = 0; Output = ((@('true') * 7) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'list_stress_cross_subtrees'; Status = 0; Output = ((@('true') * 5) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'list_stress_nested_iteration'; Status = 0; Output = ((@('true') * 5) -join "`n") },
            @{ Name = 'list_stress_nested_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a list during iteration'; SweepFaults = $true },
            @{ Name = 'list_stress_constructor_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'list_stress_revalidated_index_fault'; Status = 1; Output = 'VO4 list index out of bounds'; SweepFaults = $true },
            @{ Name = 'list_stress_reserved_index_fault'; Status = 1; Output = 'VO4 list index out of bounds'; SweepFaults = $true },
            @{ Name = 'value_maps'; Status = 0; Output = ((@('true') * 13) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'value_map_duplicate'; Status = 1; Output = 'VO4 duplicate map key'; SweepFaults = $true },
            @{ Name = 'value_map_iteration_mutation'; Status = 1; Output = 'VO4 cannot structurally modify a map during iteration'; SweepFaults = $true },
            @{ Name = 'weak_maps'; Status = 0; Output = ((@('true') * 11) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'weak_key_maps'; Status = 0; Output = ((@('true') * 14) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'weak_key_embedded_maps'; Status = 0; Output = ((@('true') * 13) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'weak_key_embedded_argument_expired'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_key_embedded_constructor_expired'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_key_embedded_reentrant_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during element construction'; SweepFaults = $true },
            @{ Name = 'weak_key_embedded_null_fault'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_key_embedded_duplicate_fault'; Status = 1; Output = 'VO4 duplicate map key'; SweepFaults = $true },
            @{ Name = 'weak_key_embedded_missing_fault'; Status = 1; Output = 'VO4 map key does not exist'; SweepFaults = $true },
            @{ Name = 'embedded_identity_collections'; Status = 0; Output = ((@('true') * 12) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_missing_update'; Status = 1; Output = 'VO4 map key does not exist'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_nested'; Status = 0; Output = ((@('true') * 9) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_ancestor_expiration'; Status = 0; Output = "true`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_ancestor_replace'; Status = 0; Output = 'true'; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_weak_update'; Status = 0; Output = ((@('true') * 3) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_exceptions'; Status = 0; Output = ((@('true') * 10) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_randomized'; Status = 0; Output = ((@('true') * 3) -join "`n"); AllocationLimit = 1024; RuntimeValidation = $true },
            @{ Name = 'embedded_set_algebra'; Status = 0; Output = ((@('true') * 13) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'embedded_set_algebra_generic'; Status = 0; Output = 'true'; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'embedded_set_algebra_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a set during iteration'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_reentrant_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during element construction'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_set_reentrant_fault'; Status = 1; Output = 'VO4 cannot structurally modify a set during element construction'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_set_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a set during iteration'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_update_expired_fault'; Status = 1; Output = 'VO4 map key does not exist'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'embedded_identity_replace_expired_fault'; Status = 1; Output = 'VO4 map key does not exist'; SweepFaults = $true; RuntimeValidation = $true },
            @{ Name = 'weak_key_nested_lifetime'; Status = 0; Output = ((@('true') * 4) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'weak_key_maps_generic'; Status = 0; Output = 'true'; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'weak_key_map_null_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_key_map_expired_assignment'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_key_map_revalidate'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_key_map_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during iteration'; SweepFaults = $true },
            @{ Name = 'weak_key_map_duplicate'; Status = 1; Output = 'VO4 duplicate map key'; SweepFaults = $true },
            @{ Name = 'weak_key_map_exception'; Status = 0; Output = "true`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'dual_weak_maps'; Status = 0; Output = ((@('true') * 13) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'dual_weak_maps_generic'; Status = 0; Output = 'true'; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'dual_weak_null_key'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'dual_weak_null_value'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'dual_weak_expired_key'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'dual_weak_expired_value'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'dual_weak_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during iteration'; SweepFaults = $true },
            @{ Name = 'weak_map_prune_iteration'; Status = 0; Output = 'true' },
            @{ Name = 'weak_expiration_nested_iteration'; Status = 0; Output = ((@('true') * 5) -join "`n"); RuntimeValidation = $true },
            @{ Name = 'weak_list_null_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_map_null_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_list_expired_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_map_expired_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'embedded_maps'; Status = 0; Output = ((@('true') * 8) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'embedded_map_constructor_exception'; Status = 0; Output = "true`ntrue`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'embedded_map_constructor_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'embedded_map_reentrant_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during element construction'; SweepFaults = $true },
            @{ Name = 'embedded_map_duplicate'; Status = 1; Output = 'VO4 duplicate map key'; SweepFaults = $true },
            @{ Name = 'embedded_map_missing'; Status = 1; Output = 'VO4 map key does not exist'; SweepFaults = $true },
            @{ Name = 'embedded_map_replace_iteration'; Status = 1; Output = 'VO4 cannot structurally modify a map during iteration'; SweepFaults = $true },
            @{ Name = 'map_pair_values'; Status = 0; Output = ((@('true') * 5) -join "`n") },
            @{ Name = 'map_pair_weak'; Status = 0; Output = ((@('true') * 6) -join "`n") },
            @{ Name = 'map_pair_embedded'; Status = 0; Output = ((@('true') * 5) -join "`n") },
            @{ Name = 'map_pair_values_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'map_pair_weak_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'map_pair_embedded_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during iteration'; SweepFaults = $true },
            @{ Name = 'map_stress_order_churn'; Status = 0; Output = ((@('true') * 18) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'map_stress_shared_collections'; Status = 0; Output = ((@('true') * 9) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'map_stress_shared_collections_fault'; Status = 1; Output = 'VO4 cannot structurally modify a map during iteration'; SweepFaults = $true },
            @{ Name = 'generic_values'; Status = 0; Output = ((@('true') * 12) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'generic_inference'; Status = 0; Output = ((@('true') * 20) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'generic_constraints'; Status = 0; Output = "5`ntrue`ntrue`ntrue`ntrue`ntrue`n12`n14`n7`n-1`n8`n8`ntrue`ntrue`ntrue`ntrue`ntrue`nitem:9`n9`n8`n20`n11`n11"; RuntimeValidation = $true },
            @{ Name = 'generic_named_constraints'; Status = 0; Output = "9`n9`n7`n9`n9`n9`n7`n9`n9`n-1`ntrue`n12"; RuntimeValidation = $true },
            @{ Name = 'generic_named_constraint_exception'; Status = 0; Output = 'failed:8:item:7'; RuntimeValidation = $true },
            @{ Name = 'generic_multiple_constraints'; Status = 0; Output = "16`n16`nitem:4`n9`n9`n9`n9`n-2`n12`ntrue`n14"; RuntimeValidation = $true },
            @{ Name = 'generic_multiple_constraint_exception'; Status = 0; Output = 'failed:8:item:7'; RuntimeValidation = $true },
            @{ Name = 'generic_hashable'; Status = 0; Output = "true`ntrue`ntrue`ntrue`ntrue`n42`nname:5`n6`n16`ntrue`nitem:1`nname:5`n7`n1"; RuntimeValidation = $true; AllocationLimit = 256 },
            @{ Name = 'generic_hashable_exception'; Status = 0; Output = 'failed:8'; RuntimeValidation = $true },
            @{ Name = 'generic_methods'; Status = 0; Output = "42`nitem:7`nstatic`ntrue`nnamed`ntrue`ntrue`ntrue`nstatic:12`n9`n-1`nfixed`nrecursive:2`n-1`ninherited`n3`nvalue:4`nafter`n8`nswitch`n9`nswitch" },
            @{ Name = 'generic_method_receivers'; Status = 0; Output = "original:1`nreplacement`nvalue:2`nupdated" },
            @{ Name = 'generic_method_exception'; Status = 0; Output = 'failed:item:7' },
            @{ Name = 'generic_type_methods'; Status = 0; Output = "first:1`n2`n7`n9`n9`n7`nstatic`n3`ninitialized`nvalue`n4`n10`ntrue`ntrue`ndone:5`nupdated`n17`npair`ntrue`noriginal:6`nreplacement" },
            @{ Name = 'generic_type_method_exception'; Status = 0; Output = "failed:item:7`njob:item:8" },
            @{ Name = 'generic_interfaces'; Status = 0; Output = "42`nitem:7`nitem:7`nnote:8`nnote:8`nnote:8`nmapped:12`nlabel:5`nitem:7`nitem:7`ntrue`nexpired`nlate:9"; RuntimeValidation = $true; AllocationLimit = 128 },
            @{ Name = 'generic_interface_exception'; Status = 0; Output = 'failed:item:7'; RuntimeValidation = $true },
            @{ Name = 'generic_interface_methods'; Status = 0; Output = "3`n8`n5`nitem:6`nlabel:5`n12`n1`n11`n13`n15`n14`n17`n3`ntrue`ntrue`n21`nlate:9`n-1`n0`n-1`ntrue"; RuntimeValidation = $true; AllocationLimit = 256 },
            @{ Name = 'generic_interface_method_exception'; Status = 0; Output = 'failed:item:7'; RuntimeValidation = $true },
            @{ Name = 'generic_inheritance'; Status = 0; Output = "note:3`nnote:3`nvalue:4`nleaf:box:5:5`n6`n103`ntrue`n10`nready`nleaf:box:8:9"; RuntimeValidation = $true },
            @{ Name = 'generic_inheritance_exception'; Status = 0; Output = 'child:item:7'; RuntimeValidation = $true },
            @{ Name = 'abstract_generic_classes'; Status = 0; Output = "tea`ntrue`nnote:base:tea:view`n3`nvalue:4`ngeneric:base:coffee:view`ntrue`ngeneric:base:late:view"; RuntimeValidation = $true },
            @{ Name = 'abstract_generic_exception'; Status = 0; Output = 'child:item:7'; RuntimeValidation = $true },
            @{ Name = 'generic_inferred_string_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'generic_weak'; Status = 0; Output = ((@('true') * 12) -join "`n") },
            @{ Name = 'generic_weak_scope'; Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 2 },
            @{ Name = 'generic_weak_temporary'; Status = 0; Output = "true`ntrue"; OnlyOwnerBeforeWeakAfter = 2 },
            @{ Name = 'generic_weak_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'generic_weak_fields'; Status = 0; Output = ((@('true') * 8) -join "`n") },
            @{ Name = 'generic_weak_field_owner_first'; Status = 0; Output = "true`ntrue"; OnlyOwnerBeforeWeakAfter = 3 },
            @{ Name = 'generic_weak_field_target_first'; Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 3 },
            @{ Name = 'generic_weak_field_constructor_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'managed_structs'; Status = 0; Output = ((@('true') * 11) -join "`n"); AllocationLimit = 256 },
            @{ Name = 'managed_struct_collections'; Status = 0; Output = ((@('true') * 6) -join "`n"); AllocationLimit = 256 },
            @{ Name = 'managed_nested_collection_cleanup'; Status = 0; Output = ((@('true') * 6) -join "`n"); CollectionCleanupProbe = $true; AllocationLimit = 256 },
            @{ Name = 'managed_nested_collection_replacement'; Status = 0; Output = ((@('true') * 4) -join "`n"); CollectionReplacementProbe = $true },
            @{ Name = 'managed_struct_scope_fallthrough'; Sources = @('managed_struct_scope/fallthrough.vo4', 'managed_struct_scope/types.vo4'); Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 3 },
            @{ Name = 'managed_struct_scope_break'; Sources = @('managed_struct_scope/break.vo4', 'managed_struct_scope/types.vo4'); Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 3 },
            @{ Name = 'managed_struct_scope_continue'; Sources = @('managed_struct_scope/continue.vo4', 'managed_struct_scope/types.vo4'); Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 3 },
            @{ Name = 'managed_struct_scope_early_return'; Sources = @('managed_struct_scope/early_return.vo4', 'managed_struct_scope/types.vo4'); Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 3 },
            @{ Name = 'generic_structs'; Status = 0; Output = ((@('true') * 11) -join "`n") },
            @{ Name = 'generic_struct_copy'; FixtureRoot = $exampleRoot; Sources = @('47_generic_structs\main.vo4'); Status = 0; Output = "3`n42"; NoAllocations = $true },
            @{ Name = 'generic_embedded_classes'; Status = 0; Output = ((@('true') * 5) -join "`n") },
            @{ Name = 'generic_embedded_scope'; Status = 0; Output = 'true'; EmptyBeforeCallocAfter = 3 },
            @{ Name = 'generic_embedded_child_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'generic_embedded_owner_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'generic_string_fault'; Status = 1; Output = 'VO4 integer arithmetic error'; SweepFaults = $true },
            @{ Name = 'generic_modules'; Sources = @('modules/generic_app/main.vo4'); Status = 0; Output = "true`ntrue`ntrue`ntrue`ntrue" },
            @{ Name = 'generic_collection_modules'; Sources = @('modules\generic_collection_app\main.vo4'); Status = 0; Output = "true`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'nullable_struct_modules'; Sources = @('modules\nullable_struct_app\main.vo4'); Status = 0; Output = "true`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'generic_callable_modules'; Sources = @('modules\generic_callable_app\main.vo4'); Status = 0; Output = ((@('true') * 5) -join "`n"); AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'generic_method_modules'; Sources = @('modules/generic_method_app/main.vo4'); Status = 0; Output = "module`n7`nitem:8`ngeneric`n9`nstruct" },
            @{ Name = 'generic_constraint_modules'; Sources = @('modules/generic_constraint_app/main.vo4'); Status = 0; Output = "5`ntrue`n14"; RuntimeValidation = $true },
            @{ Name = 'generic_named_bound_modules'; Sources = @('modules/generic_named_bound_app/main.vo4'); Status = 0; Output = "item:7`n5"; RuntimeValidation = $true },
            @{ Name = 'multiple_constraint_modules'; Sources = @('modules/multiple_constraint_app/main.vo4'); Status = 0; Output = 'item:7'; RuntimeValidation = $true },
            @{ Name = 'generic_hashable_modules'; Sources = @('modules/generic_hashable_app/main.vo4'); Status = 0; Output = 'true'; RuntimeValidation = $true },
            @{ Name = 'generic_interface_modules'; Sources = @('modules/generic_interface_app/main.vo4'); Status = 0; Output = "package:7`nmodule`ncross:2`ntrue"; RuntimeValidation = $true },
            @{ Name = 'generic_inheritance_modules'; Sources = @('modules/generic_inheritance_app/main.vo4'); Status = 0; Output = "custom:tea:1`ndecorated:coffee`nlabel:sugar"; RuntimeValidation = $true },
            @{ Name = 'sets'; Status = 0; Output = ((@('true') * 16) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'weak_sets'; Status = 0; Output = ((@('true') * 17) -join "`n"); AllocationLimit = 256; RuntimeValidation = $true },
            @{ Name = 'weak_sets_generic'; Status = 0; Output = "true`ntrue`ntrue`ntrue"; AllocationLimit = 128; RuntimeValidation = $true },
            @{ Name = 'weak_set_null_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_set_expired_insert'; Status = 1; Output = 'VO4 cannot insert a null or expired weak reference'; SweepFaults = $true },
            @{ Name = 'weak_set_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a set during iteration'; SweepFaults = $true },
            @{ Name = 'set_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a set during iteration'; SweepFaults = $true },
            @{ Name = 'set_destination_iteration_fault'; Status = 1; Output = 'VO4 cannot structurally modify a set during iteration'; SweepFaults = $true },
            @{ Name = 'set_stress_union_aliases'; Status = 0; Output = ((@('true') * 4) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'set_stress_intersection_aliases'; Status = 0; Output = ((@('true') * 4) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'set_stress_difference_aliases'; Status = 0; Output = ((@('true') * 4) -join "`n"); AllocationLimit = 128 },
            @{ Name = 'weak_lists'; Status = 0; Output = "4`ntrue`n8`n8`n0`n8`n8`n0`n8" },
            @{ Name = 'weak_list_auto_cleanup'; Status = 0; Output = "true`n9`n2`n9`n1`n0`n9`n0" },
            @{ Name = 'string_values'; Status = 0; Output = "true`nold:5|new:7`nold:5`nnew:7`ngone`n1234567890123456789012345678901old:5true`nfalse" },
            @{ Name = 'string_fault'; Status = 1; Output = 'VO4 integer arithmetic error' },
            @{ Name = 'string_operations'; Status = 0; Output = (@(("Ch{0}o B{1}nh" -f [char]0xe0, [char]0xec), 'true', 'true', 'true', 'false', '5', '4', '2', '4', '1', 'true', 'true', 'true', '0', '0', 'Hello', 'true', 'bba', ("|B|{0}|n|h|" -f [char]0xec), 'x', 'keep', 'trim', '117', ("Ch{0}o B{1}nh!!!" -f [char]0xe0, [char]0xec), 'true', 'true', '4') -join "`n") },
            @{ Name = 'string_queries'; Status = 0; Output = "true`ntrue`ntrue`n5`n4"; NoAllocations = $true },
            @{ Name = 'string_parse_int64'; Status = 0; Output = ((@('true') * 18) -join "`n"); NoAllocations = $true },
            @{ Name = 'string_parse_int64_temporary'; Status = 0; Output = ((@('true') * 4) -join "`n") },
            @{ Name = 'numeric_conversions'; Status = 0; Output = ((@('true') * 25) -join "`n"); NoAllocations = $true },
            @{ Name = 'numeric_conversion_temporary'; Status = 0; Output = "number`ntrue`nmeasurement`ntrue" },
            @{ Name = 'conversion_matrix'; Status = 0; Output = ((@('input evaluated','true','value evaluated','true','true','true','integer error','true','true','true','boolean error') + @('true') * 6 + @('float error') + @('true') * 6 + @('narrowing error') + @('true') * 3) -join "`n") },
            @{ Name = 'conversion_parse_noalloc'; Status = 0; Output = ((@('true') * 6) -join "`n"); NoAllocations = $true },
            @{ Name = 'float_formatting'; Status = 0; Output = ((@('1.40129846e-45') * 3 + @('true') + @('1.7976931348623157e+308') * 3 + @('true','true','true','-0') + @('true') * 4) -join "`n") },
            @{ Name = 'string_search_and_transform'; Status = 0; Output = (@('1', '7', '-1', '-1', '0', '11', 'true', 'false', 'false', 'true', 'false', 'false', '12', '2', '1', '-1', '1', '0', 'true', 'true', 'true', 'true', 'true', 'true', 'true', 'true', 'bbaa', 'aaaa', 'bbbb', 'true', 'true', '|', 'true', 'true', '12', '24') -join "`n") },
            @{ Name = 'string_repeat_fault'; Status = 1; Output = 'VO4 string repeat count must be nonnegative' },
            @{ Name = 'unicode_case'; Status = 0; Output = ((@('true') * 24) -join "`n") },
            @{ Name = 'unicode_case_queries'; Status = 0; Output = "true`ntrue`ntrue"; NoAllocations = $true },
            @{ Name = 'string_slice'; Status = 0; Output = ((@('true') * 8) -join "`n") },
            @{ Name = 'string_slice_negative'; Status = 1; Output = 'VO4 string slice bounds out of range' },
            @{ Name = 'string_slice_reversed'; Status = 1; Output = 'VO4 string slice bounds out of range' },
            @{ Name = 'string_slice_past_end'; Status = 1; Output = 'VO4 string slice bounds out of range' },
            @{ Name = 'string_slice_empty_past_end'; Status = 1; Output = 'VO4 string slice bounds out of range' },
            @{ Name = 'class_methods'; Status = 0; Output = "node:5`nchild:7`ntrue`nskipped`nrevalidated" },
            @{ Name = 'method_fault'; Status = 1; Output = 'VO4 integer arithmetic error' },
            @{ Name = 'constructors'; Status = 0; Output = "dog:root`ndog:child`ntrue`ndog:new`ntrue`ndog:child" },
            @{ Name = 'constructor_fault'; Status = 1; Output = "dog:1`nVO4 integer arithmetic error"; Unordered = $true },
            @{ Name = 'inheritance'; Status = 0; Output = "8`nbase:3`nleaf:3`nchild:4`ntrue" },
            @{ Name = 'inheritance_fault'; Status = 1; Output = "derived:base:ok`nVO4 integer arithmetic error"; Unordered = $true },
            @{ Name = 'virtual_methods'; Status = 0; Output = "base:Rex:live`ndog:base:Rex:source:Dot:weak`ncat:sibling`nexpired" },
            @{ Name = 'abstract_interfaces'; Status = 0; Output = "P:2`nP:2`npup:P:2:base`npup:P:2:argument`nskipped`ntrue`nplain:argument" },
            @{ Name = 'receiver_lifetime'; Status = 0; Output = "node:4`n5`nnode:4`nexpired`ntrue" },
            @{ Name = 'nullable_values'; Status = 0; Output = "true`ntrue`n9`nfalse`n2.5`n1.5`ntrue`ntrue`ntrue`nname:4`nname:4`ntrue`ntrue`nentry:5`n0`ntrue`nexpired" },
            @{ Name = 'nullable_string_fault'; Status = 1; Output = 'VO4 integer arithmetic error' },
            @{ Name = 'struct_values'; Status = 0; Output = "true`ntrue`ntrue`n7`n4`ntrue`ntrue`ntrue`n1"; NoAllocations = $true },
            @{ Name = 'struct_class_field'; Status = 0; Output = "6`n7`ntrue" },
            @{ Name = 'struct_methods'; Status = 0; Output = "0`n12`n10`n12`ntrue`n7"; NoAllocations = $true },
            @{ Name = 'struct_method_snapshot'; Status = 0; Output = "6`n52" },
            @{ Name = 'struct_constructor_fault'; Status = 1; Output = 'VO4 integer arithmetic error' },
            @{ Name = 'multifile'; Sources = @('multifile/main.vo4', 'multifile/library.vo4'); Status = 0; Output = "4`n9`n4`n3`n2`n123`ntrue`nfalse`n10`n10" },
            @{ Name = 'modules'; Sources = @('modules/app/main.vo4'); Status = 0; Output = "42`n11`n20`n9`n42`ntrue`ntrue`nvalue:8" },
            @{ Name = 'import_styles'; Sources = @('modules/import_styles/main.vo4'); Status = 0; Output = "19`n42`n42`n8`nvalue:10`n30" },
            @{ Name = 'recursive_cleanup'; Status = 1; Output = 'VO4 integer arithmetic error' },
            @{ Name = 'list_bounds_fault'; Status = 1; Output = 'VO4 list index out of bounds' },
            @{ Name = 'weak_fault'; FixtureRoot = $weakLifetimeRoot; Status = 1; Output = 'VO4 integer arithmetic error' }
            @{ Name = 'cleanup_discard_weak_rhs'; Status = 0; Output = "true`n17" },
            @{ Name = 'cleanup_discard_list_constructor'; Status = 0; Output = "child:0`ntrue" }
        )
        if ($focused) {
            $unknown = @($TestCase | Where-Object { $_ -notin $cases.Name })
            if ($unknown.Count) {
                throw "Unknown test case(s): $($unknown -join ', ')"
            }
            $cases = @($cases | Where-Object { $_.Name -in $TestCase })
        }
        foreach ($case in $cases) {
            $files = if ($case.Sources) { $case.Sources } else { $case.Name + '.vo4' }
            $sourceRoot = if ($case.FixtureRoot) { $case.FixtureRoot } else { $fixtureRoot }
            $sources = @($files | ForEach-Object { Join-Path $sourceRoot $_ })
            & $compiler --emit-c @sources program.c
            if ($LASTEXITCODE) { throw "VO4 compilation failed for $($case.Name)" }
            $defines = @()
            if ($case.CollectionCleanupProbe) {
                $defines += '-DCOLLECTION_CLEANUP_PROBE'
            }
            if ($case.CollectionReplacementProbe) {
                Copy-Item -LiteralPath (Join-Path $fixtureRoot 'collection_replacement_probe.h') -Destination 'collection_replacement_probe.h'
                $defines += '-DCOLLECTION_REPLACEMENT_PROBE'
            }
            if ($case.RuntimeValidation) {
                $defines += '-DVO4_RUNTIME_VALIDATE'
            }
            if ($case.EmptyBeforeCallocAfter) {
                $defines += "-DEXPECT_EMPTY_BEFORE_CALLOC_AFTER=$($case.EmptyBeforeCallocAfter)"
            }
            if ($case.OnlyOwnerBeforeWeakAfter) {
                $defines += "-DEXPECT_ONLY_OWNER_BEFORE_WEAK_AFTER=$($case.OnlyOwnerBeforeWeakAfter)"
            }
            $probeName = "probe-$($case.Name).exe"
            $probePath = Join-Path $scratchPath $probeName
            $probeFiles += $probeName
            & $tcc '-Wl,--dynamicbase' @defines -o $probeName probe.c
            if ($LASTEXITCODE) { throw "Allocation probe build failed for $($case.Name)" }
            Invoke-CheckedProgram $probePath @() $case.Status $case.Output -Unordered:([bool]$case.Unordered)

            if ($case.Status -eq 0 -or $case.SweepFaults) {
                $limit = if ($case.AllocationLimit) { $case.AllocationLimit } else { 64 }
                for ($failure = 1; $failure -le $limit; $failure++) {
                    $result = Invoke-Captured $probePath @($failure)
                    if ($case.Status -eq 0 -and $result.Status -eq 0) { break }
                    if ($case.SweepFaults -and $result.Status -eq $case.Status -and $result.Text -ceq $case.Output) { break }
                    if ($result.Status -ne 1 -or $result.Text -notmatch '(?m)^VO4 ((embedded )?object allocation|embedded list allocation|map allocation|set allocation|weak handle acquisition|string allocation|exception storage) failed$') {
                        throw "Unexpected result injecting allocation failure $failure into $($case.Name): $($result.Text)"
                    }
                }
                if ($failure -gt $limit) { throw "Allocation sweep exceeded its limit for $($case.Name)" }
                if ($case.NoAllocations -and $failure -ne 1) { throw "Unexpected allocation in $($case.Name)" }
                Write-Output "PASS $($case.Name), including $($failure - 1) allocation failures"
            } else {
                Write-Output "PASS $($case.Name)"
            }
        }

        if ($focused) { return }

        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'embedded_probe.h') -Destination 'embedded_probe.h'
        $probeFiles += 'embedded-probe.exe'
        & $tcc '-Wl,--dynamicbase' -DEMBEDDED_PROBE -o embedded-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Embedded runtime probe build failed' }
        Invoke-CheckedProgram '.\embedded-probe.exe' @() 0 ''
        Write-Output 'PASS list runtime cleanup, including clear and target expiration'

        $mapSource = Join-Path $fixtureRoot 'value_maps.vo4'
        & $compiler --emit-c $mapSource program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for the map runtime probe' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'map_probe.h') -Destination 'map_probe.h'
        $probeFiles += 'map-probe.exe'
        & $tcc '-Wl,--dynamicbase' -DMAP_PROBE -o map-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Map runtime probe build failed' }
        $mapProbe = Invoke-Captured '.\map-probe.exe' @()
        if ($mapProbe.Status -ne 0 -or
            $mapProbe.Text -notmatch '^PASS 768 forced-collision map operations, \d+ entry allocation failures, and \d+ growth failures\nPASS 1024 forced-collision set operations and \d+ aliased set-operation allocation failures$') {
            throw "Map runtime probe failed ($($mapProbe.Status)): $($mapProbe.Text)"
        }
        Write-Output $mapProbe.Text
        Write-Output 'PASS map collisions, ordered rehash, allocation rollback, and cleanup'

        & $compiler --emit-c (Join-Path $fixtureRoot 'weak_sets.vo4') program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for the weak set runtime probe' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'weak_set_probe.h') -Destination 'weak_set_probe.h'
        $probeFiles += 'weak-set-probe.exe'
        & $tcc '-Wl,--dynamicbase' '-DVO4_RUNTIME_VALIDATE' -DWEAK_SET_PROBE -o weak-set-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Weak set runtime probe build failed' }
        Invoke-CheckedProgram '.\weak-set-probe.exe' @() 0 ''
        Write-Output 'PASS weak set bounded churn and aliased union allocation rollback'

        & $compiler --emit-c (Join-Path $fixtureRoot 'embedded_set_algebra.vo4') program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for embedded set algebra rollback' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'embedded_set_algebra_probe.h') -Destination 'embedded_set_algebra_probe.h'
        $probeFiles += 'embedded-set-algebra-probe.exe'
        & $tcc '-Wl,--dynamicbase' '-DVO4_RUNTIME_VALIDATE' -DEMBEDDED_SET_ALGEBRA_PROBE -o embedded-set-algebra-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Embedded set algebra rollback probe build failed' }
        Invoke-CheckedProgram '.\embedded-set-algebra-probe.exe' @() 0 ''
        Write-Output 'PASS embedded set algebra allocation rollback and target expiration'

        & $compiler --emit-c (Join-Path $fixtureRoot 'weak_key_map_probe.vo4') program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for the weak key map runtime probe' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'weak_key_map_probe.h') -Destination 'weak_key_map_probe.h'
        $probeFiles += 'weak-key-map-probe.exe'
        & $tcc '-Wl,--dynamicbase' '-DVO4_RUNTIME_VALIDATE' -DWEAK_KEY_MAP_PROBE -o weak-key-map-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Weak key map runtime probe build failed' }
        Invoke-CheckedProgram '.\weak-key-map-probe.exe' @() 0 ''
        Write-Output 'PASS weak key map randomized lifetime model, bounded churn, and allocation rollback'

        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'deep_weak_cascade_probe.c') -Destination 'deep_weak_cascade_probe.c'
        $probeFiles += 'deep-weak-cascade-probe.exe', 'deep_weak_cascade_probe.c'
        & $tcc '-Wl,--dynamicbase' -o deep-weak-cascade-probe.exe deep_weak_cascade_probe.c
        if ($LASTEXITCODE) { throw 'Deep weak cascade probe build failed' }
        Invoke-CheckedProgram '.\deep-weak-cascade-probe.exe' @() 0 ''
        Write-Output 'PASS deep weak cascade iterative cleanup and allocation accounting'

        & $compiler --emit-c (Join-Path $fixtureRoot 'weak_key_embedded_deep.vo4') program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for deep embedded-map cascade' }
        $probeFiles += 'deep-weak-embedded-language.exe'
        & $tcc '-Wl,--dynamicbase' '-DLANGUAGE_CASCADE_PROBE' -o deep-weak-embedded-language.exe deep_weak_cascade_probe.c
        if ($LASTEXITCODE) { throw 'Deep embedded-map cascade build failed' }
        Invoke-CheckedProgram '.\deep-weak-embedded-language.exe' @() 0 "true`ntrue"
        Write-Output 'PASS deep weak-key embedded-map cascade and allocation accounting'

        & $compiler --emit-c (Join-Path $fixtureRoot 'embedded_identity_nested.vo4') program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for nested embedded identity stress' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'embedded_identity_stress_probe.h') -Destination 'embedded_identity_stress_probe.h'
        $probeFiles += 'embedded-identity-stress.exe', 'embedded-identity-stress-validate.exe'
        & $tcc '-Wl,--dynamicbase' '-DEMBEDDED_IDENTITY_STRESS' -o embedded-identity-stress.exe deep_weak_cascade_probe.c
        if ($LASTEXITCODE) { throw 'Embedded identity stress probe build failed' }
        Invoke-CheckedProgram '.\embedded-identity-stress.exe' @() 0 ''
        & $tcc '-Wl,--dynamicbase' '-DEMBEDDED_IDENTITY_STRESS' '-DVO4_RUNTIME_VALIDATE' -o embedded-identity-stress-validate.exe deep_weak_cascade_probe.c
        if ($LASTEXITCODE) { throw 'Validated embedded identity stress probe build failed' }
        Invoke-CheckedProgram '.\embedded-identity-stress-validate.exe' @() 0 ''
        Write-Output 'PASS nested embedded identity churn and mixed weak/embedded cascades'

        & $compiler --emit-c (Join-Path $fixtureRoot 'dual_weak_probe.vo4') program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for the dual weak map runtime probe' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'dual_weak_probe.h') -Destination 'dual_weak_probe.h'
        $probeFiles += 'dual-weak-probe.exe'
        & $tcc '-Wl,--dynamicbase' '-DVO4_RUNTIME_VALIDATE' -DDUAL_WEAK_PROBE -o dual-weak-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Dual weak map runtime probe build failed' }
        Invoke-CheckedProgram '.\dual-weak-probe.exe' @() 0 ''
        Write-Output 'PASS dual weak map bounded churn and allocation rollback'

        $managedSource = Join-Path $fixtureRoot 'managed_structs.vo4'
        & $compiler --emit-c $managedSource program.c
        if ($LASTEXITCODE) { throw 'VO4 compilation failed for the managed struct copy probe' }
        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'managed_struct_probe.h') -Destination 'managed_struct_probe.h'
        $probeFiles += 'managed-struct-probe.exe'
        & $tcc '-Wl,--dynamicbase' -DMANAGED_STRUCT_PROBE -o managed-struct-probe.exe probe.c
        if ($LASTEXITCODE) { throw 'Managed struct copy probe build failed' }
        Invoke-CheckedProgram '.\managed-struct-probe.exe' @() 0 ''
        Write-Output 'PASS managed struct copy rollback preserves source and destination at both allocation failures'

        Copy-Item -LiteralPath (Join-Path $fixtureRoot 'compiler_cleanup_probe.h') -Destination 'compiler_cleanup_probe.h'
        $units = $coreUnits + $semaUnits + $frontendUnits + $codegenUnits
        $probeFiles += 'compiler-probe.exe'
        & $tcc '-Wl,--dynamicbase' -DCOMPILER_PROBE @compilerIncludes -o compiler-probe.exe probe.c @units
        if ($LASTEXITCODE) { throw 'Compiler cleanup probe build failed' }
        $inputs = 'struct_class_field', 'reject_cleanup_unterminated', 'reject_struct_recursive', 'reject_receiver_after_call' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @inputs
        if ($LASTEXITCODE) { throw "Compiler cleanup probe failed ($LASTEXITCODE)" }
        $genericInputs = 'generic_inferred_string_fault', 'reject_generic_inference', 'reject_generic_inference_conflict', 'reject_generic_value_argument', 'reject_generic_type_count' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @genericInputs
        if ($LASTEXITCODE) { throw "Generic compiler cleanup probe failed ($LASTEXITCODE)" }
        $closureInputs = 'nested_closures_fault', 'reject_nested_closure_owner', 'reject_nested_closure_local_owner' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @closureInputs
        if ($LASTEXITCODE) { throw "Nested closure compiler cleanup probe failed ($LASTEXITCODE)" }
        $boundInputs = 'bound_methods_fault', 'reject_bound_method_mismatch', 'reject_bound_method_weak_access', 'reject_bound_method_private' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @boundInputs
        if ($LASTEXITCODE) { throw "Bound method compiler cleanup probe failed ($LASTEXITCODE)" }
        $weakReturnInputs = @(@('weak_returns_fault') + $weakReturnRejections) |
            ForEach-Object { Join-Path $weakReturnRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @weakReturnInputs
        if ($LASTEXITCODE) { throw "Weak return compiler cleanup probe failed ($LASTEXITCODE)" }
        $patternInputs = 'generic_pattern_cleanup', 'reject_generic_inference', 'reject_generic_type_count' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @patternInputs
        if ($LASTEXITCODE) { throw "Generic pattern compiler cleanup probe failed ($LASTEXITCODE)" }
        $probeFiles += 'generic-contract-probe.exe'
        & $tcc '-Wl,--dynamicbase' '-DCOMPILER_PROBE' '-DGENERIC_CONTRACT_PROBE' @compilerIncludes -o generic-contract-probe.exe probe.c @units
        if ($LASTEXITCODE) { throw 'Generic contract compiler probe build failed' }
        $contractInputs = 'generic_contract_cleanup', 'reject_generic_interface_generic_method' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\generic-contract-probe.exe @contractInputs
        if ($LASTEXITCODE) { throw "Generic contract compiler cleanup probe failed ($LASTEXITCODE)" }
        $weakGenericInputs = 'generic_weak_fault', 'reject_generic_object_value', 'reject_generic_object_conflict' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @weakGenericInputs
        if ($LASTEXITCODE) { throw "Weak generic compiler cleanup probe failed ($LASTEXITCODE)" }
        $interfaceInputs = 'generic_interface_compiler_cleanup', 'reject_generic_interface_invariant', 'reject_generic_interface_signature', 'reject_generic_interface_constraint' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @interfaceInputs
        if ($LASTEXITCODE) { throw "Generic interface compiler cleanup probe failed ($LASTEXITCODE)" }
        $interfaceMethodInputs = 'generic_interface_method_cleanup', 'reject_generic_method_constraints', 'reject_generic_method_type_pattern', 'reject_generic_method_named_constraint', 'reject_generic_method_type_argument' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @interfaceMethodInputs
        if ($LASTEXITCODE) { throw "Generic interface method compiler cleanup probe failed ($LASTEXITCODE)" }
        $inheritanceInputs = 'generic_inheritance_compiler_cleanup', 'reject_generic_inheritance_cycle', 'reject_generic_inheritance_override', 'reject_generic_inheritance_constraint' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @inheritanceInputs
        if ($LASTEXITCODE) { throw "Generic inheritance compiler cleanup probe failed ($LASTEXITCODE)" }
        $abstractGenericInputs = 'abstract_generic_compiler_cleanup', 'reject_abstract_generic_new', 'reject_abstract_generic_missing_override', 'reject_abstract_generic_bad_override' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @abstractGenericInputs
        if ($LASTEXITCODE) { throw "Abstract generic compiler cleanup probe failed ($LASTEXITCODE)" }
        $constraintInputs = 'generic_constraint_compiler_cleanup', 'reject_constraint_numeric_string', 'reject_constraint_integer_float', 'reject_constraint_unmanaged_struct', 'reject_constraint_unmanaged_inferred' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @constraintInputs
        if ($LASTEXITCODE) { throw "Generic constraint compiler cleanup probe failed ($LASTEXITCODE)" }
        $namedConstraintInputs = 'generic_named_constraint_cleanup', 'reject_named_constraint_base', 'reject_named_constraint_interface', 'reject_named_constraint_dependent', 'reject_named_constraint_unused' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @namedConstraintInputs
        if ($LASTEXITCODE) { throw "Named generic constraint compiler cleanup probe failed ($LASTEXITCODE)" }
        $multipleConstraintInputs = 'generic_multiple_constraint_cleanup', 'reject_multiple_constraint_base', 'reject_multiple_constraint_interface', 'reject_multiple_constraint_managed', 'reject_multiple_constraint_contradiction' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @multipleConstraintInputs
        if ($LASTEXITCODE) { throw "Multiple generic constraint compiler cleanup probe failed ($LASTEXITCODE)" }
        $hashableInputs = 'generic_hashable_cleanup', 'reject_hashable_float', 'reject_hashable_nested', 'reject_hashable_late', 'reject_hashable_recursive', 'reject_hashable_conflict' |
            ForEach-Object { Join-Path $fixtureRoot ($_ + '.vo4') }
        & .\compiler-probe.exe @hashableInputs
        if ($LASTEXITCODE) { throw "Hashable generic constraint compiler cleanup probe failed ($LASTEXITCODE)" }

        $rejections = @{
            reject_hashable_float = "type argument for 'T' must be a hashable type"
            reject_hashable_nested = "generic type argument 'Outer' must be a hashable type"
            reject_hashable_object = "type argument for 'T' must be a hashable type"
            reject_hashable_callable = "type argument for 'T' must be a hashable type"
            reject_hashable_callable_explicit = "generic type argument 'Callback' must be a hashable type"
            reject_hashable_conflict = "type parameter 'T' cannot combine object and value constraints"
            reject_hashable_late = "must be a hashable type"
            reject_hashable_recursive = 'recursive inline struct'
            reject_hashable_interface = "type argument for 'T' must be a hashable type"
            reject_hashable_integer = "type argument for 'T' must be a hashable type"
            reject_hashable_unmanaged = "type argument for 'T' must be an unmanaged value"
            reject_multiple_constraint_base = "type argument 'Other' must extend 'Base'"
            reject_multiple_constraint_interface = "type argument 'Item' must implement 'Named'"
            reject_multiple_constraint_class = "type argument 'Item' must implement 'Named'"
            reject_multiple_constraint_numeric = "type argument for 'T' must be an integer type"
            reject_multiple_constraint_managed = "generic type argument 'Outer' must be an unmanaged value"
            reject_multiple_constraint_struct = "type argument for 'T' must be a numeric type"
            reject_multiple_constraint_contradiction = "type parameter 'T' cannot combine object and value constraints"
            reject_multiple_constraint_named_value = "type parameter 'T' cannot combine object and value constraints"
            reject_multiple_constraint_missing = "unknown class 'Missing'"
            reject_multiple_constraint_syntax = 'expected a class or interface constraint'
            reject_named_constraint_base = "type argument 'Other' must extend 'Base'"
            reject_named_constraint_interface = "type argument 'Other' must implement 'Reader'"
            reject_named_constraint_class = "type argument 'Other' must implement 'Reader'"
            reject_named_constraint_generic = "type argument 'TextReader' must implement 'Reader'"
            reject_named_constraint_dependent = "type argument 'TextReader' must implement 'Reader'"
            reject_named_constraint_unused = "unknown class 'Missing'"
            reject_named_constraint_struct = "struct 'Record' is a value and cannot be used as an object reference"
            reject_named_constraint_value = "type argument for 'T' must be a class"
            reject_named_constraint_nullable = "a class or interface constraint cannot be nullable"
            reject_constraint_numeric_string = "type argument for 'T' must be a numeric type"
            reject_constraint_numeric_nullable = "type argument for 'T' must be a numeric type"
            reject_constraint_numeric_explicit_nullable = "type argument for 'T' must be a numeric type"
            reject_constraint_numeric_enum = "type argument for 'T' must be a numeric type"
            reject_constraint_integer_float = "type argument for 'T' must be an integer type"
            reject_constraint_integer_bool = "type argument for 'T' must be an integer type"
            reject_constraint_method_numeric = "type argument for 'U' must be a numeric type"
            reject_constraint_unmanaged_string = "type argument for 'T' must be an unmanaged value"
            reject_constraint_unmanaged_nullable_string = "type argument for 'T' must be an unmanaged value"
            reject_constraint_unmanaged_struct = "generic type argument 'Outer' must be an unmanaged value"
            reject_constraint_unmanaged_inferred = "type argument for 'T' must be an unmanaged value"
            reject_constraint_object = "type argument for 'T' must be an unmanaged value"
            reject_constraint_class = "expected 'object', got 'unmanaged'"
            reject_constraint_interface = "expected 'value', got 'numeric'"
            reject_unsafe_scope = "unknown variable 'v_hidden'"
            reject_unsafe_no_block = "expected '{'"
            reject_generic_inference = "cannot infer type arguments for 'identity'"
            reject_generic_inference_conflict = "conflicting inferred types string and bool for 'first'"
            reject_generic_inference_result = "cannot infer type arguments for 'default_value'"
            reject_generic_type_count = "wrong number of type arguments to 'identity'"
            reject_generic_value_argument = 'expected int64, got string'
            reject_generic_class_type = "generic type argument 'Note' must be a defined value type"
            reject_generic_weak_parameter = "generic function parameter 'w_note' must be a value"
            reject_generic_struct_managed_type = "generic type argument 'Label' must be an unmanaged value"
            reject_generic_struct_weak_field = "struct field 'w_note' requires a primitive, string, supported nullable, or struct value"
            reject_generic_struct_string_type = "type argument for 'T' must be an unmanaged value"
            reject_generic_struct_nullable_string_type = "type argument for 'T' must be an unmanaged value"
            reject_generic_struct_recursive = 'recursive inline struct'
            reject_generic_struct_mismatch = 'expected Pair'
            reject_generic_class_prefix = "object type parameter 'T' requires a w_ or e_ field"
            reject_generic_weak_field_type = "expected weak reference to 'Note', got 'Other'"
            reject_generic_class_value = "type argument for 'T' must be a class"
            reject_generic_class_constructor = 'constructor must match class'
            reject_generic_object_prefix = "object type parameter 'T' requires a w_ or _w_ parameter"
            reject_generic_object_value = "type argument for 'T' must be a class"
            reject_generic_object_struct = "struct 'Point' is a value and cannot be used as an object reference"
            reject_generic_object_null = "cannot infer type arguments for 'expired'"
            reject_generic_object_conflict = "conflicting inferred class types Note and Other for 'absent'"
            reject_generic_collection_ownership = 'generic collection argument has incompatible element ownership'
            reject_generic_collection_conflict = "conflicting inferred class types Item and Other for 'inspect'"
            reject_generic_collection_null_inference = "cannot infer type arguments for 'inspect'"
            reject_generic_collection_interface = "method 'count' must be public and match interface 'Reader'"
            reject_generic_collection_explicit = "expected weak reference to 'Item', got 'Other'"
            reject_generic_collection_nested = 'generic collection argument has incompatible element type'
            reject_nullable_struct_cycle = "recursive inline struct 'Recursive'"
            reject_nullable_generic_struct_cycle = "recursive inline struct 'Box#1'"
            reject_nullable_struct_key = "type 'Measurement?' is not a supported set element"
            reject_nullable_struct_generic_key = "generic type argument 'Measurement' must be a hashable type"
            reject_nullable_struct_nonnullable = 'expected non-null Point, got nullable Point'
            reject_nullable_struct_exception = 'functions cannot return exception values'
            reject_nullable_struct_class = 'only value types can be marked nullable'
            reject_nullable_struct_collection_mismatch = 'weak reference requires a matching object or embedded-list type'
            reject_nullable_struct_mutation = 'use a fallback before accessing a field or method of a nullable struct'
            reject_nullable_struct_method = 'use a fallback before accessing a field or method of a nullable struct'
            reject_nullable_struct_field = 'use a fallback before accessing a field of a nullable struct result'
            reject_generic_weak_list_value = 'collection object type must be a class'
            reject_generic_embed_map_value = 'collection object type must be a class'
            reject_map_key = "type 'Point' is not a supported map key"
            reject_nullable_float_map_key = "type 'float64?' is not a supported map key"
            reject_nullable_float_set = "type 'float64?' is not a supported set element"
            reject_weak_map_value_type = "expected weak reference to 'Note', got 'Other'"
            reject_weak_key_map_mismatch = "expected weak reference to 'Item', got 'Other'"
            reject_weak_key_map_embedded_value = 'embedded map insert expects a key and new Item(...)'
            reject_dual_weak_key = "expected weak reference to 'Key', got 'Other'"
            reject_dual_weak_value = "expected weak reference to 'Value', got 'Other'"
            reject_embedded_map_assignment = 'embedded map elements require insert or replace with a constructor'
            reject_strong_field = "object field 's_child' requires w_ or e_"
            reject_strong_parameter = "object parameter 's_node' requires w_"
            reject_weak_method_dot = "use '?.' for this method call"
            reject_owner_return_value = "strong owner 's_node' can only be used for field access"
            reject_generic_owner_argument = "strong owner 's_node' can only be used for field access"
            reject_exception_object_field = "exception field 'w_node' must be a primitive, string, or enum value"
            reject_instance_static_method = "static method 'value' must be called on its class"
            reject_class_instance_method = "instance method 'value' requires an object receiver"
            reject_static_strong_reassignment = "cannot reassign static strong property 's_root'"
            reject_static_collection_arguments = 'this constructor expects no arguments'
            reject_static_collection_reassignment = "cannot reassign static strong property 's_names'"
            reject_static_virtual_method = 'static methods cannot be abstract, virtual, or overrides'
            reject_set_element_type = "type 'float64' is not a supported set element"
            reject_weak_set_mismatch = "expected weak reference to 'Item', got 'Other'"
            reject_weak_set_generic_mismatch = 'expected weak reference to'
            reject_strong_closure_capture = "closure cannot capture strong owner 's_node'; capture a weak reference"
            reject_return_closure_owner = "capturing closure owner 's_callback' cannot be returned"
            reject_set_index = 'set elements are accessed with contains() or for-in'
            reject_list_pair_iteration = 'key/value for-in requires a map'
            reject_map_pair_type = 'for-in value binding must match the map value type'
            reject_list_join_type = 'join requires List<string>'
            reject_list_search_weak = "expected weak reference to 'Item', got 'Other'"
            reject_list_search_type = 'expected int64, got string'
            reject_list_join_separator = 'expected string, got int64'
            reject_list_insert_embedded = 'embedded list insertAt expects an index and new Note(...)'
            reject_embedded_add_existing = 'embedded list add expects new Note(...)'
            reject_embedded_add_wrong_class = "embedded list add requires a constructor for 'Note'"
            reject_nullable_string_method = 'expected non-null string, got nullable string'
            reject_parse_int64_nullable = 'expected non-null int64, got nullable int64'
            reject_numeric_conversion_nullable = 'expected non-null int64, got nullable int64'
            reject_numeric_conversion_float32 = 'expected float64, got float32'
            reject_numeric_conversion_wrong_type = 'expected int64, got float64'
            reject_numeric_conversion_argument = "numeric conversion 'toFloat64' uses '.' and takes no arguments"
            reject_numeric_conversion_nullable_receiver = 'expected non-null float64, got nullable float64'
            reject_cast_value_source = 'expected a managed object reference'
            reject_cast_list_source = 'cast source must be a class or interface reference'
            reject_cast_value_target = "struct 'Record' is a value and cannot be used as an object reference"
            reject_cast_owner_escape = "constructor 'this' cannot escape"
            reject_cast_assignment = "expected weak reference to 'Cat', got 'Dog'"
            reject_type_test_value_source = 'expected a managed object reference'
            reject_type_test_list_source = 'type test source must be a class or interface reference'
            reject_type_test_value_target = "struct 'Record' is a value and cannot be used as an object reference"
            reject_smart_after_assignment = "class 'Animal' has no method 'name'"
            reject_smart_after_branch = "class 'Animal' has no method 'name'"
            reject_smart_loop_assignment = "class 'Animal' has no method 'name'"
            reject_smart_outside_if = "class 'Animal' has no method 'name'"
            reject_smart_try_assignment = "class 'Animal' has no method 'name'"
            reject_smart_switch_assignment = "class 'Animal' has no method 'name'"
            reject_string_method_arity = "string method 'replaceAll' expects 2 argument(s)"
            reject_string_repeat_type = 'expected int64, got string'
            reject_weak_list_element = "expected weak reference to 'Item', got 'Other'"
            reject_value_list_element = 'expected int64, got string'
            reject_list_iteration_type = 'for-in binding must match the list element type'
            reject_list_iteration_prefix = 'for-in element requires a matching v_ or w_ binding'
            reject_weak_dot = "use '?.' for weak field access"
            reject_weak_type = ("expected weak reference to 'Ch{0}', got 'M{1}o'" -f [char]0xF3, [char]0xE8)
            reject_nullable = 'expected non-null int64, got nullable int64'
            reject_owner_reassignment = ("cannot reassign strong owner 's_n{0}t'" -f [char]0xFA)
            reject_embedded_transfer = "embedded field 'e_child' requires new Node() or null"
            reject_embedded_dot = "use '?.' for embedded field access"
            reject_list_index_assignment = 'embedded list elements cannot be assigned'
            reject_this_dot = "use '?.' for weak field access"
            reject_private_method = "method '_update' is private"
            reject_nullable_method = 'expected non-null int64, got nullable int64'
            reject_constructor_this_escape = "constructor 'this' cannot escape"
            reject_constructor_method = "constructor 'this' cannot call instance methods"
            reject_constructor_arity = "too few arguments to 'constructor'"
            reject_constructor_weak_this = "use '.' for strong field access"
            reject_inheritance_cycle = 'inheritance cycle'
            reject_late_super = 'super(...) must be the first statement of a derived constructor'
            reject_missing_super_arguments = 'derived constructor must call super(...) with arguments'
            reject_inherited_private = "field '_v_secret' is private"
            reject_protected_field = "field 'v_secret' is protected"
            reject_protected_method = "method 'update' is protected"
            reject_nonvirtual_override = "method 'value' has no virtual base method to override"
            reject_override_signature = "override 'value' must match the base signature"
            reject_override_visibility = "override 'update' must preserve base visibility"
            reject_missing_override = 'virtual overrides require override'
            reject_abstract_new = "cannot construct abstract class 'Animal'"
            reject_missing_abstract_override = "class 'Dog' must implement abstract method 'speak'"
            reject_missing_interface_method = "class 'Dog' must implement 'Speaker.speak'"
            reject_interface_signature = "method 'speak' must be public and match interface 'Speaker'"
            reject_interface_protected = "method 'speak' must be public and match interface 'Speaker'"
            reject_interface_new = "cannot construct interface 'Speaker'"
            reject_structural_interface = "expected weak reference to 'Speaker', got 'Dog'"
            reject_receiver_after_call = 'expected non-null string, got nullable string'
            reject_receiver_after_branch = 'expected non-null string, got nullable string'
            reject_nullable_unwrap = 'expected non-null int64, got nullable int64'
            reject_nullable_prefix = "value name 'w_text' requires v_ or _v_"
            reject_struct_weak_reference = "struct 'Point' is a value and cannot be used as an object reference"
            reject_struct_weak_field = "struct field 'w_node' requires a primitive, string, supported nullable, or struct value"
            reject_struct_recursive = 'recursive inline struct'
            reject_struct_temporary_write = 'struct field assignment requires a mutable local'
            reject_struct_this_escape = "struct 'this' cannot escape"
            reject_struct_mutating_temporary = 'struct field assignment requires a mutable local'
            reject_struct_mutating_weak_field = 'struct field assignment requires a mutable local'
            reject_struct_custom_constructor_arity = "too many arguments to 'constructor'"
            reject_exception_rethrow = 'rethrow is only permitted inside a catch clause'
            reject_exception_field_write = 'exception fields are immutable'
            reject_exception_non_exception_catch = "catch type 'Note' is not an exception"
            reject_cleanup_unterminated = 'unterminated block comment'
            reject_duplicate_arity = "duplicate function 'choose' with 1 parameters"
            reject_unknown_named_argument = "unknown named argument 'v_other' to 'score'"
            reject_duplicate_named_argument = "duplicate argument 'v_points' to 'score'"
            reject_missing_named_argument = "missing named argument 'v_points' to 'score'"
            reject_enum_overflow = 'enum member value does not fit its backing type'
            reject_enum_duplicate = 'duplicate enum value'
            reject_enum_implicit_conversion = 'expected State, got int64'
            reject_enum_builtin_override = "enum method 'count' conflicts with a built-in method"
            reject_switch_nonexhaustive = "non-exhaustive switch expression for enum 'State'"
            reject_switch_nested_type = 'struct pattern type does not match the switch value'
            reject_switch_nested_arity = "struct pattern for 'Inner' must bind all 2 field(s)"
            reject_switch_nullable_nested_duplicate = 'duplicate switch pattern'
            reject_switch_nullable_nested_unreachable = 'duplicate switch pattern'
            reject_switch_nullable_nested_type = 'struct pattern type does not match the switch value'
            reject_generic_callable_constraint = "type argument for 'T' must be an integer type"
            reject_generic_callable_arity = "wrong number of type arguments to 'Transform'"
            reject_generic_callable_mismatch = 'closure parameter does not match callable'
            reject_generic_callable_strong_capture = "closure cannot capture strong owner 's_item'"
            reject_nested_closure_owner = "closure cannot capture strong owner 's_item'"
            reject_nested_closure_local_owner = "closure cannot capture strong owner 's_item'"
            reject_bound_method_mismatch = "method 'read' does not match callable 'Reader'"
            reject_bound_method_weak_access = "use '?.' for this method call"
            reject_bound_method_private = "method '_read' is private"
            reject_weak_return_mismatch = "expected weak reference to 'Item', got 'Other'"
            reject_weak_return_callable_mismatch = "function 'wrong' does not match callable 'Reader'"
            reject_weak_return_override = "override 'read' must match the base signature"
            reject_generic_callable_own_return = "capturing closure owner 's_callback' cannot be returned"
            reject_generic_method_conflict = 'conflicting inferred types'
            reject_generic_method_nongeneric = "method 'get' is not generic"
            reject_generic_method_virtual = 'generic methods cannot be virtual, abstract, or overrides'
            reject_generic_method_no_inference = 'cannot infer type arguments'
            reject_generic_method_temporary = 'struct field assignment requires a mutable local'
            reject_generic_method_wrong_type = 'expected bool, got int64'
            reject_generic_type_method_class_shadow = "method type parameter 'T' conflicts with enclosing type parameter"
            reject_generic_type_method_struct_shadow = "method type parameter 'T' conflicts with enclosing type parameter"
            reject_generic_type_method_wrong_owner_argument = "expected weak reference to 'Note', got 'Other'"
            reject_generic_type_method_virtual = 'generic methods cannot be virtual, abstract, or overrides'
            reject_generic_type_method_constraint = "type argument for 'U' must be a class"
            reject_generic_interface_invariant = 'expected weak reference'
            reject_generic_interface_variance = 'expected weak reference'
            reject_generic_interface_signature = "method 'read' must be public and match interface"
            reject_generic_interface_constraint = "generic type argument 'Note' must be a defined value type"
            reject_generic_interface_arity = "wrong number of type arguments to 'Reader'"
            reject_generic_interface_missing_args = "generic interface 'Reader' requires explicit type arguments"
            reject_generic_interface_embed = 'interface references must be weak'
            reject_generic_interface_generic_method = "method 'read' must be public and match interface 'Reader"
            reject_generic_method_constraints = "method 'identity' has constraints incompatible with interface 'Numeric'"
            reject_generic_method_type_pattern = "method 'read' must be public and match interface 'PairReader'"
            reject_generic_method_named_constraint = "cannot prove method 'read' accepts all constraints of interface 'Reader'"
            reject_generic_method_type_argument = "type argument for 'T' must be an integer type"
            reject_generic_method_named_parameter = "method 'call' must be public and match interface 'Caller'"
            reject_generic_method_arity = "method 'call' must be public and match interface 'Caller'"
            reject_generic_method_dependent_constraint = "cannot prove method 'read' accepts all constraints of interface 'Reader'"
            reject_generic_interface_duplicate = "duplicate interface 'Reader'"
            reject_generic_inheritance_cycle = 'inheritance cycle involving'
            reject_generic_inheritance_late_cycle = 'inheritance cycle involving'
            reject_generic_inheritance_mutual_cycle = 'inheritance cycle involving'
            reject_generic_inheritance_growth = 'generic class specialization limit exceeded'
            reject_generic_inheritance_missing_super = 'derived constructor must call super(...) with arguments'
            reject_generic_inheritance_override = "override 'read' must match the base signature"
            reject_generic_inheritance_constraint = "type argument for 'T' must be a class"
            reject_generic_inheritance_interface = 'extends requires a base class'
            reject_generic_inheritance_variance = 'expected weak reference'
            reject_generic_inheritance_type_parameter = 'extending a type parameter directly is not supported'
            reject_abstract_generic_new = 'cannot construct abstract class'
            reject_abstract_generic_new_parameter = 'cannot construct abstract class'
            reject_abstract_generic_missing_override = "must implement abstract method 'read'"
            reject_abstract_generic_bad_override = "override 'read' must match the base signature"
            reject_abstract_generic_concrete = "abstract method 'read' requires an abstract class"
            reject_abstract_generic_method = 'generic methods cannot be virtual, abstract, or overrides'
            reject_switch_duplicate = 'duplicate switch pattern'
            reject_switch_null_exhaustiveness = "nullable enum switch expression must include 'case null'"
            reject_embedded_identity_set_algebra = 'embedded set algebra requires a weak set destination with the same element type'
            reject_embedded_set_algebra_wrong_destination = 'embedded set algebra requires a weak set destination with the same element type'
        }
        foreach ($name in $rejections.Keys) {
            $sourceRoot = if ($name -in $weakReturnRejections) { $weakReturnRoot } else { $fixtureRoot }
            $source = Join-Path $sourceRoot ($name + '.vo4')
            $result = Invoke-Captured $compiler @('--emit-c', $source, 'rejected.c')
            if ($result.Status -ne 1 -or !$result.Text.Contains($rejections[$name]) -or (Test-Path -LiteralPath rejected.c)) {
                throw "Unexpected result for ${name}: $($result.Text)"
            }
            Write-Output "PASS $name"
        }
        $badLibrary = Join-Path $fixtureRoot 'multifile/bad_library.vo4'
        $goodFile = Join-Path $exampleRoot '01_hello\main.vo4'
        $result = Invoke-Captured $compiler @('--emit-c', $goodFile, $badLibrary, 'rejected.c')
        if ($result.Status -ne 1 -or !$result.Text.Contains("${badLibrary}:2:") -or
            (Test-Path -LiteralPath rejected.c)) {
            throw "Unexpected multi-file diagnostic: $($result.Text)"
        }
        Write-Output 'PASS multi-file diagnostics identify the source file'

        $moduleRejections = @{
            multiple_constraint_private = "'generic_named_bound_lib.Hidden' is private to module 'generic_named_bound_lib'"
            generic_named_bound_private = "'generic_named_bound_lib.Hidden' is private to module 'generic_named_bound_lib'"
            generic_private = "'generic_library._copy' is private to module 'generic_library'"
            generic_method_private = "method '_private' is private"
            generic_type_method_private = "method '_private' is private"
            generic_interface_private = "'generic_interface_lib.InternalReader' is private to module 'generic_interface_lib'"
            generic_inheritance_private = "'generic_inheritance_lib._Hidden' is private to module 'generic_inheritance_lib'"
            private_app = "'geometry._multiply' is private to module 'geometry'"
            internal_app = "'geometry.internal_number' is private to module 'geometry'"
            private_type_app = "'geometry._Hidden' is private to module 'geometry'"
            cycle_a = 'circular import'
            indirect_cycle_a = 'circular import'
            missing_app = "could not load module 'unknown_module'"
            unqualified_app = "unknown callable function 'scale'"
            private_export = "private name '_secret' cannot be public"
            alias_private = "'geometry._multiply' is private to module 'geometry'"
            select_private = "'geometry._multiply' is private to module 'geometry'"
            select_private_class = "'geometry._PrivateCounter' is private to module 'geometry'"
            select_internal = "'geometry.internal_number' is private to module 'geometry'"
            select_unknown = "module 'geometry' has no declaration 'Missing'"
            select_collision = "imported name 'rectangle' conflicts with a declaration in module 'select_collision'"
            duplicate_alias = "duplicate import binding 'geo'"
            duplicate_selection = "duplicate import binding 'Point'"
            alias_original = "module 'geometry' is not imported in this file"
            select_unlisted = "unknown callable function 'scale'"
            select_file_local = "unknown callable function 'scale'"
            select_wildcard = 'unexpected source byte 0x2a'
            select_private_overload = "'geometry.scale' is private to module 'geometry'"
        }
        foreach ($name in $moduleRejections.Keys) {
            $source = Join-Path $fixtureRoot "modules/$name/main.vo4"
            $result = Invoke-Captured $compiler @('--emit-c', $source, 'rejected.c')
            if ($result.Status -ne 1 -or !$result.Text.Contains($moduleRejections[$name]) -or
                (Test-Path -LiteralPath rejected.c)) {
                throw "Unexpected module diagnostic for ${name}: $($result.Text)"
            }
            Write-Output "PASS module rejection $name"
        }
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
