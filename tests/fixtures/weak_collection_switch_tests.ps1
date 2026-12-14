param([Parameter(Mandatory=$true)][string]$Compiler)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ("vo4-weak-switches-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $root | Out-Null

function Write-Fixture($relative, $text) {
    $path = Join-Path $root $relative
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $path) | Out-Null
    [IO.File]::WriteAllText($path, $text, [Text.UTF8Encoding]::new($false))
}
function Run-Compiler($directory, [string[]]$arguments) {
    Push-Location (Join-Path $root $directory)
    try {
        $ErrorActionPreference = 'Continue'
        $output = & $Compiler @arguments 2>&1
        return @{ Status = $LASTEXITCODE; Text = ($output -join "`n") }
    } finally { Pop-Location }
}
function Expect($result, $success, $message) {
    if (($result.Status -eq 0) -ne $success -or ($message -and !$result.Text.Contains($message))) {
        throw "Unexpected compiler result $($result.Status): $($result.Text)"
    }
}

try {
    Write-Fixture 'direct\sets.vo4' 'class Item {} void main() { Set<weak Item> s_items = new Set<weak Item>(); }'
    Write-Fixture 'direct\maps.vo4' 'class Item {} void main() { Map<weak Item, int64> s_items = new Map<weak Item, int64>(); }'
    Write-Fixture 'direct\embedded.vo4' 'class Item {} void main() { Map<weak Item, embed Item> s_items = new Map<weak Item, embed Item>(); }'
    Write-Fixture 'direct\generic.vo4' 'class Item {} class Unused<T : object> { Set<weak Item> e_items; } void main() {}'
    Write-Fixture 'direct\genericmap.vo4' 'class Item {} void unused<T : value>() { Map<weak Item, int64> s_items = new Map<weak Item, int64>(); } void main() {}'
    Write-Fixture 'direct\genericsignatureset.vo4' 'void unused<T : object>(Set<weak T> w_items) {} void main() {}'
    Write-Fixture 'direct\genericsignaturemap.vo4' 'void unused<T : object>(Map<weak T, int64> w_items) {} void main() {}'
    $setError = 'weak sets are disabled by compiler option'
    $mapError = 'weak map keys are disabled by compiler option'
    foreach ($case in @(
        @{ File = 'sets.vo4'; Flag = '--no-weak-sets'; Error = $setError },
        @{ File = 'maps.vo4'; Flag = '--no-weak-map-keys'; Error = $mapError },
        @{ File = 'embedded.vo4'; Flag = '--no-weak-map-keys'; Error = $mapError },
        @{ File = 'generic.vo4'; Flag = '--no-weak-sets'; Error = $setError },
        @{ File = 'genericmap.vo4'; Flag = '--no-weak-map-keys'; Error = $mapError },
        @{ File = 'genericsignatureset.vo4'; Flag = '--no-weak-sets'; Error = $setError },
        @{ File = 'genericsignaturemap.vo4'; Flag = '--no-weak-map-keys'; Error = $mapError }
    )) {
        Expect (Run-Compiler 'direct' @('--emit-c', $case.File, 'out.c')) $true ''
        Expect (Run-Compiler 'direct' @('--emit-c', $case.Flag, $case.File, 'out.c')) $false $case.Error
    }
    Expect (Run-Compiler 'direct' @('--emit-c', '--no-weak-map-keys', 'sets.vo4', 'out.c')) $true ''
    Expect (Run-Compiler 'direct' @('--emit-c', '--no-weak-sets', 'maps.vo4', 'out.c')) $true ''
    Expect (Run-Compiler 'direct' @('--emit-c', '--no-weak-sets', '--no-weak-map-keys', 'sets.vo4', 'out.c')) $false $setError
    Expect (Run-Compiler 'direct' @('--emit-c', '--no-weak-sets', '--no-weak-map-keys', 'maps.vo4', 'out.c')) $false $mapError

    Write-Fixture 'project\app\main.vo4' 'module app; import lib; void main() { print(lib.value()); }'
    Write-Fixture 'project\lib\main.vo4' 'module lib; class Item {} class Unused<T : object> { Set<weak Item> e_items; } public int64 value() { return 1; }'
    Expect (Run-Compiler 'project' @('--emit-c', 'app\main.vo4', 'out.c')) $true ''
    Expect (Run-Compiler 'project' @('--emit-c', '--no-weak-sets', 'app\main.vo4', 'out.c')) $false $setError

    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n[dependencies]`nlib = { path = '../lib' }`n"
    Write-Fixture 'app\src\app\main.vo4' 'module app; import lib; void main() { print(lib.value()); }'
    Write-Fixture 'lib\vo4.toml' "[package]`nname = 'lib'`nkind = 'library'`n"
    Write-Fixture 'lib\src\lib\main.vo4' 'module lib; class Item {} class Unused<T : object> { Map<weak Item, int64> e_items; } public int64 value() { return 1; }'
    Expect (Run-Compiler 'app' @('build')) $true ''
    Expect (Run-Compiler 'app' @('build', '--no-weak-sets')) $true ''
    Expect (Run-Compiler 'app' @('build', '--no-weak-map-keys')) $false $mapError
    Expect (Run-Compiler 'app' @('build', '--no-weak-sets', '--no-weak-map-keys')) $false $mapError
    Write-Output 'PASS weak collection switches'
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force
}
