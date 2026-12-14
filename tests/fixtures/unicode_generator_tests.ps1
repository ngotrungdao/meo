$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$source = Join-Path $root 'scripts\generate_unicode_case.ps1'
$pythonSource = Join-Path $root 'scripts\generate_unicode_case.py'
$scratch = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("vo4-unicode-test-" + [guid]::NewGuid()))
$scripts = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'scripts')
$compiler = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'compiler')
$runtime = New-Item -ItemType Directory -Path (Join-Path $compiler.FullName 'runtime')
$data = New-Item -ItemType Directory -Path (Join-Path $scratch.FullName 'data')
$generator = Join-Path $scripts.FullName 'generate_unicode_case.ps1'
$pythonGenerator = Join-Path $scripts.FullName 'generate_unicode_case.py'
$generated = Join-Path $runtime.FullName 'unicode_case_data.h'
$inputs = 'UnicodeData.txt', 'SpecialCasing.txt', 'CaseFolding.txt', 'DerivedCoreProperties.txt', 'license.txt'
try {
    Copy-Item -LiteralPath $source -Destination $generator
    Copy-Item -LiteralPath $pythonSource -Destination $pythonGenerator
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
    & python $pythonGenerator $data.FullName
    if ($LASTEXITCODE -ne 0 -or (Get-Content -LiteralPath $generated -Raw) -cne $expected) {
        throw 'Python Unicode generator did not produce the same runtime data'
    }
    Write-Output 'PASS Unicode generator runtime output'
} finally {
    foreach ($name in $inputs) {
        $path = Join-Path $data.FullName $name
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    if (Test-Path -LiteralPath $generated) { Remove-Item -LiteralPath $generated }
    if (Test-Path -LiteralPath $generator) { Remove-Item -LiteralPath $generator }
    if (Test-Path -LiteralPath $pythonGenerator) { Remove-Item -LiteralPath $pythonGenerator }
    Remove-Item -LiteralPath $data.FullName
    Remove-Item -LiteralPath $runtime.FullName
    Remove-Item -LiteralPath $compiler.FullName
    Remove-Item -LiteralPath $scripts.FullName
    Remove-Item -LiteralPath $scratch.FullName
}
