$ErrorActionPreference = 'Stop'

$workspace = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $workspace 'transpiler\dist'
$tiny = Join-Path $workspace 'tiny'
$destination = Join-Path $dist 'executable'
$backend = Join-Path $destination 'tcc'
New-Item -ItemType Directory -Force -Path $backend | Out-Null

foreach ($item in 'tcc.exe', 'libtcc.dll', 'include', 'lib', 'COPYING') {
    Copy-Item -LiteralPath (Join-Path $tiny $item) -Destination $backend -Recurse -Force
}

$runtimeScratch = New-Item -ItemType Directory -Path (Join-Path ([IO.Path]::GetTempPath()) ("vo4-runtime-" + [guid]::NewGuid()))
try {
    Push-Location $runtimeScratch.FullName
    try {
        & (Join-Path $tiny 'tcc.exe') -ar x (Join-Path $tiny 'lib\libtcc1.a')
        if ($LASTEXITCODE -ne 0) { throw 'Could not extract the TCC startup object' }
        Copy-Item -LiteralPath (Join-Path $runtimeScratch.FullName 'crt1.o') -Destination (Join-Path $backend 'lib\crt1.o') -Force
    } finally {
        Pop-Location
    }
} finally {
    Get-ChildItem -LiteralPath $runtimeScratch.FullName -File | Remove-Item
    Remove-Item -LiteralPath $runtimeScratch.FullName
}

$codegenSources = @(& (Join-Path $PSScriptRoot 'compiler_codegen_sources.ps1'))
$parserSources = @(& (Join-Path $PSScriptRoot 'compiler_frontend_sources.ps1'))
$semaSources = @(& (Join-Path $PSScriptRoot 'compiler_sema_sources.ps1'))
$frontSources = @('compiler\src\driver\main.c', 'compiler\src\compiler.c' |
    ForEach-Object { Join-Path $workspace $_ }) + $parserSources + $semaSources
$driverSources = 'compiler\src\driver\native_headers.c', 'compiler\src\driver\native_libraries.c',
    'compiler\src\driver\native_archive.c', 'compiler\src\driver\native_pe.c',
    'compiler\src\driver\native_snapshots.c',
    'compiler\src\driver\package_manifest.c', 'compiler\src\driver\package_build.c',
    'compiler\src\driver\package_graph.c', 'compiler\src\driver\package_sources.c',
    'compiler\src\driver\package_lock.c', 'compiler\src\driver\package_native.c',
    'compiler\src\driver\package_paths.c',
    'third_party\tomlc17\tomlc17.c' | ForEach-Object { Join-Path $workspace $_ }
$sources = @($frontSources) + $codegenSources + @($driverSources)
$includes = 'compiler\include', 'compiler\src', 'compiler\runtime', 'third_party\tomlc17' |
    ForEach-Object { '-I'; Join-Path $workspace $_ }
$arguments = @('-std=c99', '-Wall', '-Wl,--dynamicbase', '-o', (Join-Path $destination 'vo4c.exe')) +
    $includes + $sources + '-lshell32'
& (Join-Path $tiny 'tcc.exe') @arguments
if ($LASTEXITCODE -ne 0) {
    throw "Could not build vo4c.exe with TCC"
}
