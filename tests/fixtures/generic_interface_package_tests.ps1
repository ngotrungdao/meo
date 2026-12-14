param([Parameter(Mandatory=$true)][string]$Compiler)

$dir = Join-Path (Get-Location) ('generic-interface-package-' + [guid]::NewGuid())
$src = Join-Path $dir 'src'
New-Item -ItemType Directory -Path $src -Force | Out-Null
try {
    foreach ($module in @('generic_interface_app', 'generic_interface_lib')) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "modules\$module") -Destination $src -Recurse
    }
    [IO.File]::WriteAllText((Join-Path $dir 'vo4.toml'),
                            "[package]`nname = 'generic_interface_app'`nkind = 'application'`n")
    Push-Location $dir
    try { $result = Invoke-Captured $Compiler @('build') } finally { Pop-Location }
    if ($result.Status -ne 0) { throw "Generic interface package build failed: $($result.Text)" }
    $result = Invoke-Captured (Join-Path $dir 'build\generic_interface_app.exe') @()
    if ($result.Status -ne 0 -or $result.Text -cne "package:7`nmodule`ncross:2`ntrue") {
        throw "Generic interface package execution failed: $($result.Text)"
    }
    Write-Output 'PASS generic interface package'
} finally {
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
