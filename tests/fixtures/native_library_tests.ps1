param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) 'native-library-tests'
$libDir = Join-Path $dir ('libs ' + [char]0x5934)
$source = Join-Path $dir 'program.vo4'
$output = Join-Path $dir 'program.c'
$exe = Join-Path $dir 'program.exe'
$exeDef = Join-Path $dir 'program.def'
$header = Join-Path $dir 'api.h'
$provider = Join-Path $dir 'provider.c'
$object = Join-Path $dir 'provider.o'
$archive = Join-Path $dir 'provider.a'
$dll = Join-Path $dir 'provider.dll'
$dataDll = Join-Path $dir 'data.dll'
$providerDef = Join-Path $dir 'provider.def'
$dataDef = Join-Path $dir 'data.def'
$dataArchive = Join-Path $dir 'data.a'
$missing = Join-Path $dir 'missing.a'
$marker = Join-Path $dir 'loaded-marker'
$loaderSource = Join-Path $dir 'loader.c'
$loaderExe = Join-Path $dir 'loader.exe'
$unicodeDll = Join-Path $libDir 'provider.dll'
$hardLink = Join-Path $dir 'alias.a'
$weakArchive = Join-Path $dir 'weak.a'
$wrongArch = Join-Path $dir 'wrong-arch.dll'
$wrongArchive = Join-Path $dir 'wrong-arch.a'
$forward = Join-Path $dir 'forward.dll'
$broken = Join-Path $dir 'broken.a'
$unindexed = Join-Path $dir 'unindexed.a'
$longArchive = Join-Path $dir 'long.a'
$badLongArchive = Join-Path $dir 'bad-long.a'
$collisionDll = Join-Path $dir 'collision.dll'
$collisionDef = Join-Path $dir 'collision.def'
$collisionArchive = Join-Path $dir 'collision.a'
$runtimeArchive = Join-Path $dir 'runtime-collision.a'
$firstArchive = Join-Path $dir 'first.a'
$secondArchive = Join-Path $dir 'second.a'
$renamedDll = Join-Path $libDir 'renamed.dll'
$deployedDll = Join-Path $dir 'renamed.dll'
$unicodeSource = Join-Path $libDir 'unicode app.vo4'
$unicodeOutput = Join-Path $libDir 'unicode app.c'
$unicodeExe = Join-Path $libDir 'unicode app.exe'
$extensionlessDll = Join-Path $libDir 'native'
$secondDll = Join-Path $dir 'provider.dll'
$probeDir = Join-Path $dir 'link-probe'
$probeBackend = Join-Path $probeDir 'tcc'
$probeLib = Join-Path $probeBackend 'lib'
$probeCompiler = Join-Path $probeDir 'vo4c.exe'
$probeTcc = Join-Path $probeBackend 'tcc.exe'
$probeDll = Join-Path $probeDir 'snapshot.dll'
$probeDeployedDll = Join-Path $dir 'snapshot.dll'
$probeMarker = Join-Path $probeDir 'marker'
$probeRuntimeFiles = @('crt1.o', 'libtcc1.a', 'msvcrt.def', 'kernel32.def') |
    ForEach-Object { Join-Path $probeLib $_ }

function Require-NativeFailure($arguments, $expected) {
    [IO.File]::WriteAllText($output, 'preserved')
    $result = Invoke-Captured $Compiler $arguments
    if ($result.Status -eq 0 -or !$result.Text.Contains($expected) -or
        [IO.File]::ReadAllText($output) -cne 'preserved') {
        throw "Expected native provider failure '$expected': $($result.Text)"
    }
}
function Require-Tcc($arguments) {
    $result = Invoke-Captured $Tcc $arguments
    if ($result.Status -ne 0) { throw "TCC native fixture failed: $($result.Text)" }
}
function Rva-Offset([byte[]]$bytes, [int]$pe, [uint32]$rva) {
    $count = [BitConverter]::ToUInt16($bytes, $pe + 6)
    $section = $pe + 24 + [BitConverter]::ToUInt16($bytes, $pe + 20)
    for ($i = 0; $i -lt $count; $i++) {
        $base = $section + 40 * $i
        $address = [BitConverter]::ToUInt32($bytes, $base + 12)
        $size = [BitConverter]::ToUInt32($bytes, $base + 16)
        if ($rva -ge $address -and [uint64]$rva -lt [uint64]$address + $size) {
            return [int]([BitConverter]::ToUInt32($bytes, $base + 20) + $rva - $address)
        }
    }
    throw "RVA not found in fixture: $rva"
}

function Read-Big32([byte[]]$bytes, [int]$offset) {
    return [uint32](([uint64]$bytes[$offset] -shl 24) -bor ([uint64]$bytes[$offset + 1] -shl 16) -bor
                    ([uint64]$bytes[$offset + 2] -shl 8) -bor $bytes[$offset + 3])
}
function Write-Big32([byte[]]$bytes, [int]$offset, [uint32]$value) {
    $bytes[$offset] = [byte](($value -shr 24) -band 255)
    $bytes[$offset + 1] = [byte](($value -shr 16) -band 255)
    $bytes[$offset + 2] = [byte](($value -shr 8) -band 255)
    $bytes[$offset + 3] = [byte]($value -band 255)
}

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    New-Item -ItemType Directory -Path $libDir | Out-Null
    [IO.File]::WriteAllText($source, 'extern "C" int64 add(int64 v_a, int64 v_b); void main() { unsafe { print(add(1, 2)); } }')
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t add(int64_t, int64_t);")
    $escapedMarker = $marker.Replace('\', '\\')
    [IO.File]::WriteAllText($provider, "#include <stdint.h>`n#include <windows.h>`n__declspec(dllexport) int64_t add(int64_t a, int64_t b) { return a + b; }`nBOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r) { if (reason == DLL_PROCESS_ATTACH) { HANDLE f = CreateFileA(`"$escapedMarker`", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); if (f != INVALID_HANDLE_VALUE) CloseHandle(f); } return 1; }")
    Require-Tcc @('-std=c99', '-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $archive, $object)
    Require-Tcc @('-shared', '-o', $dll, $provider)
    $escapedDll = $dll.Replace('\', '\\')
    [IO.File]::WriteAllText($loaderSource, "#include <windows.h>`nint main(void) { HMODULE h = LoadLibraryA(`"$escapedDll`"); if (!h) return 1; FreeLibrary(h); return 0; }")
    Require-Tcc @('-o', $loaderExe, $loaderSource)
    $result = Invoke-Captured $loaderExe @()
    if ($result.Status -ne 0 -or !(Test-Path -LiteralPath $marker)) {
        throw 'DLL load detector did not fire'
    }
    Remove-Item -LiteralPath $marker
    Copy-Item -LiteralPath $dll -Destination $unicodeDll
    $emit = @('--emit-c', '--c-header', $header, $source, $output)
    $result = Invoke-Captured $Compiler ($emit + @('--native-lib', $unicodeDll))
    if ($result.Status -ne 0 -or (Test-Path -LiteralPath $marker)) {
        throw "DLL provider inspection failed or loaded the DLL: $($result.Text)"
    }
    Remove-Item -LiteralPath $dll
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $unicodeDll, $source)
    if ($result.Status -ne 0 -or (Test-Path -LiteralPath $marker) -or (Test-Path -LiteralPath $dll)) {
        throw "DLL executable build failed, loaded, or copied the DLL: $($result.Text)"
    }
    Copy-Item -LiteralPath $unicodeDll -Destination $dll
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '3' -or !(Test-Path -LiteralPath $marker)) {
        throw "DLL executable failed: $($result.Text)"
    }
    Remove-Item -LiteralPath $marker
    $result = Invoke-Captured $Compiler ($emit + @('--native-lib', $archive, '--native-lib', $archive))
    if ($result.Status -ne 0) { throw "Valid or repeated static library failed: $($result.Text)" }
    New-Item -ItemType HardLink -Path $hardLink -Target $archive | Out-Null
    $result = Invoke-Captured $Compiler ($emit + @('--native-lib', $archive, '--native-lib', $hardLink))
    if ($result.Status -ne 0) { throw "Hard-linked library was counted twice: $($result.Text)" }
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $archive,
                                          '--native-lib', $hardLink, $source)
    if ($result.Status -ne 0) { throw "Repeated static provider failed to link: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '3') { throw "Repeated provider executable failed: $($result.Text)" }
    Require-NativeFailure ($emit + @('--native-lib', $archive, '--native-lib', $dll)) 'multiple explicitly supplied native libraries provide'
    Require-NativeFailure @('--c-header', $header, $source) "no explicitly supplied native library provides 'add'"
    Require-NativeFailure ($emit + @('--native-lib', $missing)) 'could not open native library'
    Require-NativeFailure ($emit + @('--native-lib', $provider)) 'malformed, unsupported, or incompatible'

    Copy-Item -LiteralPath $dll -Destination $renamedDll
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $renamedDll, $source)
    if ($result.Status -ne 0 -or (Test-Path -LiteralPath $deployedDll) -or (Test-Path -LiteralPath $marker)) {
        throw "Renamed DLL build failed, loaded, or copied the DLL: $($result.Text)"
    }
    Copy-Item -LiteralPath $renamedDll -Destination $deployedDll
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '3' -or !(Test-Path -LiteralPath $marker)) {
        throw "Renamed DLL import failed: $($result.Text)"
    }
    Remove-Item -LiteralPath $marker
    Copy-Item -LiteralPath $dll -Destination $extensionlessDll
    [IO.File]::WriteAllText($exe, 'previous executable')
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $extensionlessDll, $source)
    if ($result.Status -eq 0 -or !$result.Text.Contains('must have a filename extension') -or
        [IO.File]::ReadAllText($exe) -cne 'previous executable') {
        throw "Extensionless DLL was not rejected safely: $($result.Text)"
    }
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $unicodeDll,
                                          '--native-lib', $secondDll, $source)
    if ($result.Status -eq 0 -or !$result.Text.Contains('same DLL name') -or
        [IO.File]::ReadAllText($exe) -cne 'previous executable') {
        throw "Distinct DLLs with the same name were not rejected safely: $($result.Text)"
    }

    New-Item -ItemType Directory -Path $probeLib -Force | Out-Null
    Copy-Item -LiteralPath $Compiler -Destination $probeCompiler
    foreach ($path in $probeRuntimeFiles) {
        Copy-Item -LiteralPath (Join-Path (Join-Path (Split-Path -Parent $Tcc) 'lib') (Split-Path -Leaf $path)) -Destination $path
    }
    Require-Tcc @('-o', $probeTcc, (Join-Path $PSScriptRoot 'native_link_backend_probe.c'), '-lshell32')
    Copy-Item -LiteralPath $dll -Destination $probeDll
    $previousBackend = $env:VO4_NATIVE_TEST_BACKEND
    $previousLibrary = $env:VO4_NATIVE_TEST_LIBRARY
    $previousMarker = $env:VO4_NATIVE_TEST_MARKER
    try {
        $env:VO4_NATIVE_TEST_BACKEND = $Tcc
        $env:VO4_NATIVE_TEST_LIBRARY = $probeDll
        $env:VO4_NATIVE_TEST_MARKER = $probeMarker
        $result = Invoke-Captured $probeCompiler @('--c-header', $header, '--native-lib', $probeDll, $source)
    } finally {
        $env:VO4_NATIVE_TEST_BACKEND = $previousBackend
        $env:VO4_NATIVE_TEST_LIBRARY = $previousLibrary
        $env:VO4_NATIVE_TEST_MARKER = $previousMarker
    }
    if ($result.Status -ne 0 -or !(Test-Path -LiteralPath $probeMarker) -or
        [IO.File]::ReadAllText($probeMarker) -cne 'locked' -or
        [IO.File]::ReadAllText($probeDll) -cne 'changed') {
        throw "Native snapshot was not protected during linking: $($result.Text)"
    }
    Copy-Item -LiteralPath $dll -Destination $probeDeployedDll
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '3') {
        throw "Changed original library affected the linked snapshot: $($result.Text)"
    }
    Remove-Item -LiteralPath $marker

    Copy-Item -LiteralPath $source -Destination $unicodeSource
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $archive, $unicodeSource)
    if ($result.Status -ne 0) { throw "Unicode output path failed: $($result.Text)" }
    $result = Invoke-Captured $unicodeExe @()
    if ($result.Status -ne 0 -or $result.Text -cne '3') { throw "Unicode output executable failed: $($result.Text)" }

    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + 'extern int64_t helper(void); int64_t add(int64_t a, int64_t b) { return a + b + helper(); }')
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $firstArchive, $object)
    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + 'int64_t helper(void) { return 4; }')
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $secondArchive, $object)
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $firstArchive,
                                          '--native-lib', $secondArchive, $source)
    if ($result.Status -ne 0) { throw "Dependent native libraries failed to link: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '7') { throw "Dependent native libraries failed: $($result.Text)" }
    [IO.File]::WriteAllText($exe, 'previous executable')
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $firstArchive, $source)
    if ($result.Status -eq 0 -or [IO.File]::ReadAllText($exe) -cne 'previous executable') {
        throw "Unresolved native dependency did not preserve the executable: $($result.Text)"
    }
    $locked = [IO.File]::Open($exe, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::None)
    try {
        $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $archive, $source)
        if ($result.Status -eq 0 -or !$result.Text.Contains('could not save executable')) {
            throw "Locked executable was unexpectedly replaced: $($result.Text)"
        }
    } finally {
        $locked.Dispose()
    }
    if ([IO.File]::ReadAllText($exe) -cne 'previous executable') {
        throw 'Failed executable replacement changed the existing executable'
    }

    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + '__attribute__((weak)) int64_t add(int64_t a, int64_t b) { return a + b; }')
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $weakArchive, $object)
    $result = Invoke-Captured $Compiler ($emit + @('--native-lib', $weakArchive))
    if ($result.Status -ne 0) { throw "Valid weak archive definition failed: $($result.Text)" }

    $moduleDirs = @('app', 'a', 'b') | ForEach-Object { Join-Path $dir $_ }
    $moduleFiles = @($moduleDirs | ForEach-Object { Join-Path $_ 'main.vo4' })
    $moduleC = Join-Path $moduleDirs[0] 'main.c'
    $moduleExe = Join-Path $moduleDirs[0] 'main.exe'
    $moduleDll = Join-Path $moduleDirs[0] 'provider.dll'
    try {
        New-Item -ItemType Directory -Path $moduleDirs | Out-Null
        [IO.File]::WriteAllText($moduleFiles[0], 'module app; import a; import b; void main() { print(a.value() + b.value()); }')
        [IO.File]::WriteAllText($moduleFiles[1], 'module a; extern "C" int64 add(int64 v_x, int64 v_y); public int64 value() { unsafe { return add(1, 2); } }')
        [IO.File]::WriteAllText($moduleFiles[2], 'module b; extern "C" int64 add(int64 v_a, int64 v_b); public int64 value() { unsafe { return add(3, 4); } }')
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, '--native-lib', $archive, $moduleFiles[0], $output)
        if ($result.Status -ne 0) { throw "Matching module declarations should share one provider: $($result.Text)" }
        $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $archive, $moduleFiles[0])
        if ($result.Status -ne 0) { throw "Matching module declarations failed to link: $($result.Text)" }
        $result = Invoke-Captured $moduleExe @()
        if ($result.Status -ne 0 -or $result.Text -cne '10') {
            throw "Module native executable failed: $($result.Text)"
        }
        Copy-Item -LiteralPath $dll -Destination $moduleDll
        $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $dll, $moduleFiles[0])
        if ($result.Status -ne 0 -or (Test-Path -LiteralPath $marker)) {
            throw "Module DLL executable failed to link without loading: $($result.Text)"
        }
        $result = Invoke-Captured $moduleExe @()
        if ($result.Status -ne 0 -or $result.Text -cne '10' -or !(Test-Path -LiteralPath $marker)) {
            throw "Module DLL executable failed: $($result.Text)"
        }
        Remove-Item -LiteralPath $marker
    } finally {
        foreach ($path in ($moduleFiles + @($moduleC, $moduleExe, $moduleDll))) {
            if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
        }
        foreach ($path in $moduleDirs) {
            if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
        }
    }

    [IO.File]::WriteAllText($header, 'double cos(double);')
    [IO.File]::WriteAllText($source, 'extern "C" float64 cos(float64 v_x); void main() { unsafe { print(cos(0.0)); } }')
    Require-NativeFailure ($emit + @('--native-lib', $archive)) "no explicitly supplied native library provides 'cos'"
    [IO.File]::WriteAllText($provider, '__declspec(dllexport) double cos(double x) { return 123.0; }')
    Require-Tcc @('-shared', '-o', $collisionDll, $provider)
    [IO.File]::WriteAllText($provider, '__attribute__((weak)) double cos(double x) { return 123.0; }')
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $collisionArchive, $object)
    foreach ($collisionLibrary in @($collisionDll, $collisionArchive)) {
        $result = Invoke-Captured $Compiler ($emit + @('--native-lib', $collisionLibrary))
        if ($result.Status -ne 0) { throw "Collision provider validation failed: $($result.Text)" }
        [IO.File]::WriteAllText($exe, 'previous executable')
        $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $collisionLibrary, $source)
        if ($result.Status -ne 0) { throw "Collision provider build failed: $($result.Text)" }
        $result = Invoke-Captured $exe @()
        if ($result.Status -ne 0 -or $result.Text -cne '123') {
            throw "Explicit provider lost to an implicit CRT symbol: $($result.Text)"
        }
    }
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t _start(void);")
    [IO.File]::WriteAllText($source, 'extern "C" int64 _start(); void main() { unsafe { print(_start()); } }')
    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + '__attribute__((weak)) int64_t _start(void) { return 123; }')
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $runtimeArchive, $object)
    [IO.File]::WriteAllText($exe, 'previous executable')
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $runtimeArchive, $source)
    if ($result.Status -eq 0 -or !$result.Text.Contains('conflicts with the bundled TCC runtime') -or
        [IO.File]::ReadAllText($exe) -cne 'previous executable') {
        throw "TCC runtime collision was not rejected safely: $($result.Text)"
    }
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t add(int64_t, int64_t);")
    [IO.File]::WriteAllText($source, 'void main() {}')
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $archive, $source)
    if ($result.Status -ne 0) { throw "Executable with an unused native library failed: $($result.Text)" }
    [IO.File]::WriteAllText($source, 'extern "C" int64 add(int64 v_a, int64 v_b); void main() { unsafe { print(add(1, 2)); } }')

    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + '__declspec(dllexport) int64_t add = 1;')
    Require-Tcc @('-shared', '-o', $dataDll, $provider)
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $dataArchive, $object)
    Require-NativeFailure ($emit + @('--native-lib', $dataDll)) "native symbol 'add' is not a function"
    Require-NativeFailure ($emit + @('--native-lib', $dataArchive)) "native symbol 'add' is not a function"

    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + 'static int64_t add(int64_t a, int64_t b) { return a + b; } int another(void) { return 1; }')
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $missing, $object)
    Require-NativeFailure ($emit + @('--native-lib', $missing)) "no explicitly supplied native library provides 'add'"

    $bytes = [IO.File]::ReadAllBytes($dll)
    $pe = [BitConverter]::ToInt32($bytes, 60)
    $bytes[$pe + 4] = 0x4c
    $bytes[$pe + 5] = 0x01
    [IO.File]::WriteAllBytes($wrongArch, $bytes)
    Require-NativeFailure ($emit + @('--native-lib', $wrongArch)) 'malformed, unsupported, or incompatible'
    $bytes = [IO.File]::ReadAllBytes($dll)
    $exportRva = [BitConverter]::ToUInt32($bytes, $pe + 24 + 112)
    $export = Rva-Offset $bytes $pe $exportRva
    $functionRva = [BitConverter]::ToUInt32($bytes, $export + 28)
    $function = Rva-Offset $bytes $pe $functionRva
    [Array]::Copy([BitConverter]::GetBytes($exportRva), 0, $bytes, $function, 4)
    [IO.File]::WriteAllBytes($forward, $bytes)
    Require-NativeFailure ($emit + @('--native-lib', $forward)) 'forwarded DLL export'

    $bytes = [IO.File]::ReadAllBytes($archive)
    $indexSize = [int]::Parse([Text.Encoding]::ASCII.GetString($bytes, 56, 10).Trim())
    $next = 68 + $indexSize + ($indexSize % 2)
    $longName = [Text.Encoding]::ASCII.GetBytes("a_long_native_object_filename.o/`n")
    $longHeader = ('{0,-16}{1,-12}{2,-6}{3,-6}{4,-8}{5,-10}' -f '//', 0, 0, 0, '100644', $longName.Length) + [char]0x60 + "`n"
    [byte[]]$extra = New-Object byte[] (60 + $longName.Length + ($longName.Length % 2))
    [Array]::Copy([Text.Encoding]::ASCII.GetBytes($longHeader), 0, $extra, 0, 60)
    [Array]::Copy($longName, 0, $extra, 60, $longName.Length)
    if ($longName.Length % 2) { $extra[$extra.Length - 1] = 10 }
    [byte[]]$longBytes = New-Object byte[] ($bytes.Length + $extra.Length)
    [Array]::Copy($bytes, 0, $longBytes, 0, $next)
    [Array]::Copy($extra, 0, $longBytes, $next, $extra.Length)
    [Array]::Copy($bytes, $next, $longBytes, $next + $extra.Length, $bytes.Length - $next)
    $indexEntries = Read-Big32 $longBytes 68
    for ($i = 0; $i -lt $indexEntries; $i++) {
        $position = 72 + 4 * $i
        Write-Big32 $longBytes $position ((Read-Big32 $longBytes $position) + $extra.Length)
    }
    [Array]::Copy([Text.Encoding]::ASCII.GetBytes('/0'.PadRight(16)), 0, $longBytes, $next + $extra.Length, 16)
    [IO.File]::WriteAllBytes($longArchive, $longBytes)
    $result = Invoke-Captured $Compiler ($emit + @('--native-lib', $longArchive))
    if ($result.Status -ne 0) { throw "GNU long-name archive was rejected: $($result.Text)" }
    Require-Tcc @('-o', $exe, $output, $longArchive)
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '3') { throw 'GNU long-name archive did not link correctly' }
    $longBytes[$next + $extra.Length + 1] = [byte][char]'9'
    [IO.File]::WriteAllBytes($badLongArchive, $longBytes)
    Require-NativeFailure ($emit + @('--native-lib', $badLongArchive)) 'malformed, unsupported, or incompatible'
    [byte[]]$wrongObject = $bytes.Clone()
    $wrongObject[$next + 60 + 18] = 3
    $wrongObject[$next + 60 + 19] = 0
    [IO.File]::WriteAllBytes($wrongArchive, $wrongObject)
    Require-NativeFailure ($emit + @('--native-lib', $wrongArchive)) 'malformed, unsupported, or incompatible'
    [byte[]]$withoutIndex = New-Object byte[] (8 + $bytes.Length - $next)
    [Array]::Copy($bytes, 0, $withoutIndex, 0, 8)
    [Array]::Copy($bytes, $next, $withoutIndex, 8, $bytes.Length - $next)
    [IO.File]::WriteAllBytes($unindexed, $withoutIndex)
    Require-NativeFailure ($emit + @('--native-lib', $unindexed)) 'malformed, unsupported, or incompatible'
    $bytes[72] = 0
    $bytes[73] = 0
    $bytes[74] = 0
    $bytes[75] = 1
    [IO.File]::WriteAllBytes($broken, $bytes)
    Require-NativeFailure ($emit + @('--native-lib', $broken)) 'malformed, unsupported, or incompatible'
    if (Test-Path -LiteralPath $marker) { throw 'A native DLL ran during validation' }
    Write-Output 'PASS native library provider validation'
} finally {
    foreach ($path in @($source, $output, $exe, $exeDef, $header, $provider, $object, $archive, $dll,
                         $dataDll, $providerDef, $dataDef, $dataArchive, $missing, $marker, $loaderSource, $loaderExe,
                         $unicodeDll, $hardLink, $weakArchive, $wrongArch, $wrongArchive,
                         $forward, $broken, $unindexed, $longArchive, $badLongArchive,
                         $collisionDll, $collisionDef, $collisionArchive, $runtimeArchive, $firstArchive, $secondArchive,
                         $renamedDll, $deployedDll, $unicodeSource, $unicodeOutput, $unicodeExe,
                         $extensionlessDll, $probeCompiler, $probeTcc, $probeDll, $probeDeployedDll,
                         $probeMarker) + $probeRuntimeFiles) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    foreach ($path in @($probeLib, $probeBackend, $probeDir)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    if (Test-Path -LiteralPath $libDir) { Remove-Item -LiteralPath $libDir }
    Remove-Item -LiteralPath $dir
}
