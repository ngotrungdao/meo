$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Join-Path $root 'scripts\generate_unicode_case.ps1'
$legacySource = Join-Path $root 'transpiler\dist\src\generate_unicode_case.ps1'
$scratch = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("vo4-unicode-test-" + [guid]::NewGuid()))
$scripts = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'scripts')
$compiler = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'compiler')
$runtime = New-Item -ItemType Directory -Path (Join-Path $compiler.FullName 'runtime')
$transpiler = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'transpiler')
$dist = New-Item -ItemType Directory -Path (Join-Path $transpiler.FullName 'dist')
$legacy = New-Item -ItemType Directory -Path (Join-Path $dist.FullName 'src')
$data = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'data')
$generator = Join-Path $scripts.FullName 'generate_unicode_case.ps1'
$legacyGenerator = Join-Path $legacy.FullName 'generate_unicode_case.ps1'
$generated = Join-Path $runtime.FullName 'unicode_case_data.h'
$inputs = 'UnicodeData.txt', 'SpecialCasing.txt', 'CaseFolding.txt', 'DerivedCoreProperties.txt', 'license.txt'
try {
    Copy-Item -LiteralPath $source -Destination $generator
    Copy-Item -LiteralPath $legacySource -Destination $legacyGenerator
    @('0041;LATIN CAPITAL LETTER A;Lu;0;L;;;;;N;;;;0061;') |
        Set-Content -LiteralPath (Join-Path $data.FullName 'UnicodeData.txt') -Encoding UTF8
    Set-Content -LiteralPath (Join-Path $data.FullName 'SpecialCasing.txt') -Value '' -Encoding UTF8
    Set-Content -LiteralPath (Join-Path $data.FullName 'CaseFolding.txt') -Value '0041; C; 0061;' -Encoding UTF8
    Set-Content -LiteralPath (Join-Path $data.FullName 'DerivedCoreProperties.txt') -Value '0041 ; Cased' -Encoding UTF8
    Set-Content -LiteralPath (Join-Path $data.FullName 'license.txt') -Value 'Test fixture' -Encoding UTF8
    & $generator -DataDirectory $data.FullName
    if (!(Test-Path -LiteralPath $generated) -or
        !(Get-Content -LiteralPath $generated -Raw).Contains('{0x41, 0x41, {0x61}, 1}')) {
        throw 'Unicode case data was not generated in the runtime directory'
    }
    $expected = Get-Content -LiteralPath $generated -Raw
    Remove-Item -LiteralPath $generated
    & $legacyGenerator -DataDirectory $data.FullName
    if (!(Test-Path -LiteralPath $generated) -or
        (Get-Content -LiteralPath $generated -Raw) -cne $expected) {
        throw 'Legacy Unicode generator did not produce the same runtime data'
    }
    Write-Output 'PASS Unicode generator runtime output'
} finally {
    foreach ($name in $inputs) {
        $path = Join-Path $data.FullName $name
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    if (Test-Path -LiteralPath $generated) { Remove-Item -LiteralPath $generated }
    if (Test-Path -LiteralPath $generator) { Remove-Item -LiteralPath $generator }
    if (Test-Path -LiteralPath $legacyGenerator) { Remove-Item -LiteralPath $legacyGenerator }
    Remove-Item -LiteralPath $data.FullName
    Remove-Item -LiteralPath $runtime.FullName
    Remove-Item -LiteralPath $compiler.FullName
    Remove-Item -LiteralPath $legacy.FullName
    Remove-Item -LiteralPath $dist.FullName
    Remove-Item -LiteralPath $transpiler.FullName
    Remove-Item -LiteralPath $scripts.FullName
    Remove-Item -LiteralPath $scratch.FullName
}
