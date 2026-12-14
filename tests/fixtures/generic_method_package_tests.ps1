param([Parameter(Mandatory=$true)][string]$Compiler)

$dir = Join-Path (Get-Location) ('generic-method-package-' + [guid]::NewGuid())
$src = Join-Path $dir 'src'
New-Item -ItemType Directory -Path $src -Force | Out-Null
try {
    foreach ($module in @('generic_method_app', 'generic_method_lib')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "modules\$module") -Destination $src -Recurse
    }
    [IO.File]::WriteAllText((Join-Path $dir 'vo4.toml'),
                            "[package]`nname = 'generic_method_app'`nkind = 'application'`n")
    Push-Location $dir
    try { $result = Invoke-Captured $Compiler @('build') } finally { Pop-Location }
    if ($result.Status -ne 0) { throw "Generic method package build failed: $($result.Text)" }
    $result = Invoke-Captured (Join-Path $dir 'build\generic_method_app.exe') @()
    if ($result.Status -ne 0 -or $result.Text -cne "module`n7`nitem:8`ngeneric`n9`nstruct") {
        throw "Generic method package execution failed: $($result.Text)"
    }
    Write-Output 'PASS generic method package'
} finally {
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
