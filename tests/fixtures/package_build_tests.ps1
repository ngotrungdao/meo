param([Parameter(Mandatory=$true)][string]$Compiler)
$ErrorActionPreference = 'Stop'
$root = Join-Path ([IO.Path]::GetTempPath()) ("vo4-packages-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $root | Out-Null

function Write-Fixture($relative, $text) {
    $path = Join-Path $root $relative
    $parent = Split-Path -Parent $path
    New-Item -ItemType Directory -Force -Path $parent | Out-Null
    [IO.File]::WriteAllText($path, $text, [Text.UTF8Encoding]::new($false))
}
function Run-Command($directory, [string[]]$arguments) {
    Push-Location (Join-Path $root $directory)
    try {
        $ErrorActionPreference = 'Continue'
        $output = & $Compiler @arguments 2>&1
        $status = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        return @{ Status = $status; Text = ($output -join "`n") }
    } finally { Pop-Location }
}
function Run-Build($directory) { return Run-Command $directory @('build') }
function Require-Failure($result, $text) {
    if ($result.Status -eq 0 -or !$result.Text.Contains($text)) {
        throw "Expected build failure containing '$text': $($result.Text)"
    }
}
try {
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n[dependencies]`nlib = { path = '../lib' }`n"
    Write-Fixture 'app\src\app\main.vo4' 'module app; import lib; void main() { print(lib.value()); }'
    Write-Fixture 'lib\vo4.toml' "[package]`nname = 'lib'`nkind = 'library'`n"
    Write-Fixture 'lib\src\lib\main.vo4' 'module lib; public int64 value() { return 42; }'
    $result = Run-Build 'app'
    $exe = Join-Path $root 'app\build\app.exe'
    if ($result.Status -ne 0 -or !(Test-Path -LiteralPath $exe) -or !$result.Text.Contains($exe)) {
        throw "Application build failed: $($result.Text)"
    }
    $output = & $exe
    if ($LASTEXITCODE -ne 0 -or $output -cne '42') { throw 'Built application returned unexpected output' }
    $old = [IO.File]::ReadAllBytes($exe)
    Write-Fixture 'app\src\app\main.vo4' 'module app; extern "C" int64 native(); void main() {}'
    Require-Failure (Run-Build 'app') 'external functions require at least one --c-header'
    Write-Fixture 'app\src\app\main.vo4' 'module app; void main() { invalid; }'
    $result = Run-Build 'app'
    Require-Failure $result 'previous executable preserved'
    if ([Convert]::ToBase64String($old) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes($exe))) {
        throw 'Failed build modified the previous executable'
    }
    Write-Fixture 'app\src\app\main.vo4' 'module app; import lib; void main() { print(lib.value()); }'
    Write-Fixture 'lib\src\app\other.vo4' 'module app;'
    Require-Failure (Run-Build 'app') "module 'app' is visible"
    Remove-Item -LiteralPath (Join-Path $root 'lib\src\app\other.vo4')
    Write-Fixture 'lib\vo4.toml' "[package]`nname = 'lib'`nkind = 'library'`n[dependencies]`napp = { path = '../app' }`n"
    Require-Failure (Run-Build 'app') 'dependency cycle'
    Write-Fixture 'lib\vo4.toml' "[package]`nname = 'lib'`nkind = 'library'`n"
    Require-Failure (Run-Build 'lib') 'standalone library'
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`nentry = '../lib/src/lib/main.vo4'`n"
    Require-Failure (Run-Build 'app') 'entry must be'
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n"
    $lockPath = Join-Path $root 'app\build\.vo4-build.lock'
    $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None)
    try { Require-Failure (Run-Build 'app') 'cannot lock package build' } finally { $lock.Dispose() }
    Remove-Item -LiteralPath $lockPath -ErrorAction SilentlyContinue
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`nentry = 'src/alternate/start.vo4'`n"
    Write-Fixture 'app\src\alternate\start.vo4' 'module alternate; void main() { print(7); }'
    $result = Run-Build 'app'
    if ($result.Status -ne 0 -or (& $exe) -cne '7') { throw "Entry override failed: $($result.Text)" }
    Write-Fixture 'app\src\alternate\aa.vo4' 'module alternate; #'
    Write-Fixture 'app\src\alternate\start.vo4' 'module alternate; @'
    Require-Failure (Run-Build 'app') 'aa.vo4'
    Remove-Item -LiteralPath (Join-Path $root 'app\src\alternate\aa.vo4')
    Write-Fixture 'app\src\alternate\start.vo4' 'void main() { print(7); }'
    Require-Failure (Run-Build 'app') 'package source requires a module declaration'
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n[dependencies]`nlib = { path = 'C:\absolute' }`n"
    Require-Failure (Run-Build 'app') 'must have a relative path'
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n[dependencies]`nwrong = { path = '../lib' }`n"
    Require-Failure (Run-Build 'app') 'must match a library package name'
    $previous = [IO.File]::ReadAllBytes($exe)
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n[dependencies]`nlib = { git = 'https://example.test/lib.git', tag = 'v1' }`n"
    Require-Failure (Run-Build 'app') 'Git dependencies are not yet supported'
    if ([Convert]::ToBase64String($previous) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes($exe))) {
        throw 'Unsupported Git dependency modified the previous executable'
    }
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nname = 'again'`nkind = 'application'`n"
    Require-Failure (Run-Build 'app') 'invalid TOML'
    Write-Fixture 'app\vo4.toml' "[package]`nname = 'app'`nkind = 'application'`n[dependencies]`na = { path = '../a' }`nb = { path = '../b' }`n"
    Write-Fixture 'app\src\app\main.vo4' 'module app; import a; import b; void main() { print(a.value() + b.value()); }'
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`nfirst = { path = '../first' }`n"
    Write-Fixture 'b\vo4.toml' "[package]`nname = 'b'`nkind = 'library'`n[dependencies]`nsecond = { path = '../second' }`n"
    Write-Fixture 'first\vo4.toml' "[package]`nname = 'first'`nkind = 'library'`n"
    Write-Fixture 'second\vo4.toml' "[package]`nname = 'second'`nkind = 'library'`n"
    Write-Fixture 'a\src\a\a.vo4' 'module a; import helpers; public int64 value() { return helpers.number(); }'
    Write-Fixture 'b\src\b\b.vo4' 'module b; import helpers; public int64 value() { return helpers.number(); }'
    Write-Fixture 'first\src\helpers\main.vo4' 'module helpers; public int64 number() { return 40; }'
    Write-Fixture 'second\src\helpers\main.vo4' 'module helpers; public int64 number() { return 2; }'
    $result = Run-Build 'app'
    if ($result.Status -ne 0 -or (& $exe) -cne '42') { throw "Scoped dependencies failed: $($result.Text)" }
    Write-Fixture 'app\src\app\main.vo4' 'module app; import helpers; void main() { print(helpers.number()); }'
    Require-Failure (Run-Build 'app') "could not resolve module 'helpers'"
    Write-Fixture 'common\vo4.toml' "[package]`nname = 'common'`nkind = 'library'`n"
    Write-Fixture 'common\src\helpers\main.vo4' 'module helpers; public int64 number() { return 21; }'
    $alias = Join-Path $root 'common_alias'
    New-Item -ItemType Junction -Path $alias -Target (Join-Path $root 'common') | Out-Null
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`ncommon = { path = '../common' }`n"
    Write-Fixture 'b\vo4.toml' "[package]`nname = 'b'`nkind = 'library'`n[dependencies]`ncommon = { path = '../common_alias' }`n"
    Write-Fixture 'app\src\app\main.vo4' 'module app; import a; import b; void main() { print(a.value() + b.value()); }'
    $result = Run-Build 'app'
    if ($result.Status -ne 0 -or (& $exe) -cne '42') { throw "Shared dependency failed: $($result.Text)" }
    Write-Fixture 'one\vo4.toml' "[package]`nname = 'one'`nkind = 'library'`n"
    Write-Fixture 'two\vo4.toml' "[package]`nname = 'two'`nkind = 'library'`n"
    $srcOne = Join-Path $root 'one\src'
    $srcTwo = Join-Path $root 'two\src'
    New-Item -ItemType Junction -Path $srcOne -Target (Join-Path $root 'common\src') | Out-Null
    New-Item -ItemType Junction -Path $srcTwo -Target (Join-Path $root 'common\src') | Out-Null
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`none = { path = '../one' }`n"
    Write-Fixture 'b\vo4.toml' "[package]`nname = 'b'`nkind = 'library'`n[dependencies]`ntwo = { path = '../two' }`n"
    $result = Run-Build 'app'
    if ($result.Status -ne 0 -or (& $exe) -cne '42') { throw "Distinct packages sharing sources failed: $($result.Text)" }
    [IO.Directory]::Delete($srcOne)
    [IO.Directory]::Delete($srcTwo)
    [IO.Directory]::Delete($alias)
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`nfirst = { path = '../first' }`n"
    Write-Fixture 'b\vo4.toml' "[package]`nname = 'b'`nkind = 'library'`n[dependencies]`nsecond = { path = '../second' }`n"
    Write-Fixture 'app\src\app\main.vo4' 'module app; import a; import b; void main() { print(a.value() + b.value()); }'
    $outside = Join-Path $root 'outside'
    New-Item -ItemType Directory -Path $outside | Out-Null
    Write-Fixture 'outside\hidden.vo4' 'module escape; public int64 value() { return 1; }'
    $junction = Join-Path $root 'app\src\escape'
    New-Item -ItemType Junction -Path $junction -Target $outside | Out-Null
    Write-Fixture 'app\src\app\main.vo4' 'module app; import escape; void main() { print(escape.value()); }'
    Require-Failure (Run-Build 'app') 'escapes src'
    [IO.Directory]::Delete($junction)
    $unicode = 'm' + [char]0x00E8 + 'o'
    Write-Fixture 'unicode\vo4.toml' "[package]`nname = '$unicode'`nkind = 'application'`n"
    Write-Fixture "unicode\src\$unicode\main.vo4" "module $unicode; void main() { print(9); }"
    $result = Run-Build 'unicode'
    $unicodeExe = Join-Path $root "unicode\build\$unicode.exe"
    if ($result.Status -ne 0 -or !(Test-Path -LiteralPath $unicodeExe) -or (& $unicodeExe) -cne '9') {
        throw "Unicode package failed: $($result.Text)"
    }
    Write-Fixture 'app\src\app\main.vo4' 'module app; import a; import b; void main() { print(a.value() + b.value()); }'
    Require-Failure (Run-Command 'app' @('build', '--locked')) 'vo4.lock is missing'
    $result = Run-Command 'app' @('update')
    $lockFile = Join-Path $root 'app\vo4.lock'
    if ($result.Status -ne 0 -or !(Test-Path -LiteralPath $lockFile)) {
        throw "Local graph update failed: $($result.Text)"
    }
    $lockedText = [IO.File]::ReadAllText($lockFile)
    $result = Run-Command 'app' @('build', '--locked', '--offline')
    if ($result.Status -ne 0 -or (& $exe) -cne '42') { throw "Locked build failed: $($result.Text)" }
    $reordered = $lockedText.Replace("name = `"app`"`nkind = `"application`"", "kind = `"application`"`nname = `"app`"")
    if ($reordered -ceq $lockedText) { throw 'Could not reorder lockfile test fields' }
    [IO.File]::WriteAllText($lockFile, $reordered, [Text.UTF8Encoding]::new($false))
    $result = Run-Command 'app' @('build', '--locked')
    if ($result.Status -ne 0) { throw "Equivalent TOML lockfile was rejected: $($result.Text)" }
    [IO.File]::WriteAllText($lockFile, $lockedText, [Text.UTF8Encoding]::new($false))
    Write-Fixture 'a\src\a\a.vo4' 'module a; import helpers; public int64 value() { return helpers.number(); } '
    $result = Run-Command 'app' @('build', '--locked')
    if ($result.Status -ne 0 -or [IO.File]::ReadAllText($lockFile) -cne $lockedText) {
        throw "Local source edit changed the lockfile: $($result.Text)"
    }
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`nfirst = { path = '../first' }`nempty = { path = '../empty' }`n"
    Write-Fixture 'empty\vo4.toml' "[package]`nname = 'empty'`nkind = 'library'`n"
    New-Item -ItemType Directory -Path (Join-Path $root 'empty\src') | Out-Null
    Require-Failure (Run-Command 'app' @('build', '--locked')) 'vo4.lock is stale'
    if ([IO.File]::ReadAllText($lockFile) -cne $lockedText) { throw 'Stale build changed the lockfile' }
    $result = Run-Command 'app' @('update')
    if ($result.Status -ne 0) { throw "Updating changed graph failed: $($result.Text)" }
    $updatedText = [IO.File]::ReadAllText($lockFile)
    Require-Failure (Run-Command 'app' @('update', 'a.first')) 'targeted dependency updates are not yet supported'
    if ([IO.File]::ReadAllText($lockFile) -cne $updatedText) { throw 'Targeted update modified the lockfile' }
    $result = Run-Command 'app' @('update')
    if ($result.Status -ne 0 -or [IO.File]::ReadAllText($lockFile) -cne $updatedText) {
        throw 'Repeated local update was not deterministic'
    }
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`nmissing = { path = '../missing' }`n"
    Require-Failure (Run-Command 'app' @('update')) 'cannot access package directory'
    if ([IO.File]::ReadAllText($lockFile) -cne $updatedText) { throw 'Failed update changed the lockfile' }
    Write-Fixture 'a\vo4.toml' "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`nfirst = { path = '../first' }`nempty = { path = '../empty' }`n"
    [IO.File]::WriteAllText($lockFile, "format = 1`nformat = 2`n", [Text.UTF8Encoding]::new($false))
    Require-Failure (Run-Command 'app' @('build', '--locked')) 'invalid vo4.lock'

    $tcc = Join-Path (Split-Path -Parent $Compiler) 'tcc\tcc.exe'
    function Build-Archive($package, $code) {
        Write-Fixture "$package\native\code.c" $code
        $dir = Join-Path $root "$package\native"
        $ErrorActionPreference = 'Continue'
        $output = & $tcc '-c' '-o' (Join-Path $dir 'code.o') (Join-Path $dir 'code.c') 2>&1
        $status = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        if ($status -ne 0) { throw "Native fixture compile failed: $output" }
        $ErrorActionPreference = 'Continue'
        $output = & $tcc '-ar' 'rcs' (Join-Path $dir 'code.a') (Join-Path $dir 'code.o') 2>&1
        $status = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        if ($status -ne 0) { throw "Native fixture archive failed: $output" }
    }
    $appManifest = "[package]`nname = 'nativeapp'`nkind = 'application'`n[dependencies]`na = { path = '../nativea' }`nb = { path = '../nativeb' }`n"
    $aManifest = "[package]`nname = 'a'`nkind = 'library'`n[dependencies]`ncommon = { path = '../nativecommon' }`n[native]`nheaders = ['native/api.h']`nlibraries = ['native/code.a']`n"
    $bManifest = "[package]`nname = 'b'`nkind = 'library'`n[dependencies]`ncommon = { path = '../nativecommon' }`n[native]`nheaders = ['native/api.h']`nlibraries = ['native/code.a']`n"
    $commonManifest = "[package]`nname = 'common'`nkind = 'library'`n[native]`nlibraries = ['native/code.a']`n"
    Write-Fixture 'nativeapp\vo4.toml' $appManifest
    Write-Fixture 'nativea\vo4.toml' $aManifest
    Write-Fixture 'nativeb\vo4.toml' $bManifest
    Write-Fixture 'nativecommon\vo4.toml' $commonManifest
    Write-Fixture 'nativeapp\src\nativeapp\main.vo4' 'module nativeapp; import a; import b; void main() { print(a.value() + b.value()); }'
    Write-Fixture 'nativea\src\a\main.vo4' 'module a; extern "C" int64 native_a(); public int64 value() { unsafe { return native_a(); } }'
    Write-Fixture 'nativeb\src\b\main.vo4' 'module b; extern "C" int64 native_b(); public int64 value() { unsafe { return native_b(); } }'
    New-Item -ItemType Directory -Path (Join-Path $root 'nativecommon\src') | Out-Null
    Write-Fixture 'nativea\native\api.h' "#include <stdint.h>`nint64_t native_a(void);`n"
    Write-Fixture 'nativeb\native\api.h' "#include <stdint.h>`nint64_t native_b(void);`n"
    Build-Archive 'nativea' '#include <stdint.h>
int64_t native_shared(void);
int64_t native_a(void) { return native_shared() + 1; }'
    Build-Archive 'nativeb' '#include <stdint.h>
int64_t native_shared(void);
int64_t native_b(void) { return native_shared() + 1; }'
    Build-Archive 'nativecommon' '#include <stdint.h>
int64_t native_shared(void) { return 20; }'
    $nativeExe = Join-Path $root 'nativeapp\build\nativeapp.exe'
    $result = Run-Build 'nativeapp'
    if ($result.Status -ne 0 -or (& $nativeExe) -cne '42') { throw "Native diamond build failed: $($result.Text)" }
    $result = Run-Command 'nativeapp' @('update')
    if ($result.Status -ne 0) { throw "Native package lockfile update failed: $($result.Text)" }
    Write-Fixture 'nativea\vo4.toml' $aManifest.Replace("libraries = ['native/code.a']", "libraries = ['native/code.a', 'native/code.a']")
    $result = Run-Command 'nativeapp' @('build', '--locked')
    if ($result.Status -ne 0 -or (& $nativeExe) -cne '42') { throw "Repeated native path or locked build failed: $($result.Text)" }
    Write-Fixture 'nativea\vo4.toml' $aManifest
    $nativeOld = [IO.File]::ReadAllBytes($nativeExe)
    Write-Fixture 'nativeb\src\b\main.vo4' 'module b; extern "C" float64 native_a(); public int64 value() { return 1; }'
    Require-Failure (Run-Build 'nativeapp') "conflicting external declarations for 'native_a'"
    Write-Fixture 'nativeb\src\b\main.vo4' 'module b; extern "C" int64 native_b(); public int64 value() { unsafe { return native_b(); } }'
    Write-Fixture 'nativeb\native\api.h' "#include <stdint.h>`ndouble native_b(void);`n"
    Require-Failure (Run-Build 'nativeapp') 'C header signature validation failed'
    if ([Convert]::ToBase64String($nativeOld) -cne [Convert]::ToBase64String([IO.File]::ReadAllBytes($nativeExe))) {
        throw 'Failed native package build modified the previous executable'
    }
    Write-Fixture 'nativeb\native\api.h' "#include <stdint.h>`nint64_t native_b(void);`n"
    Write-Fixture 'nativea\vo4.toml' $aManifest.Replace('native/code.a', '../nativecommon/native/code.a')
    Require-Failure (Run-Build 'nativeapp') 'must name a file inside the package'
    Write-Fixture 'nativea\vo4.toml' $aManifest.Replace('native/code.a', (Join-Path $root 'nativea\native\code.a'))
    Require-Failure (Run-Build 'nativeapp') 'must name a file inside the package'
    Write-Fixture 'nativea\vo4.toml' $aManifest.Replace('native/api.h', 'native/missing.h')
    Require-Failure (Run-Build 'nativeapp') 'must name a file inside the package'
    $escapeNative = Join-Path $root 'nativea\external'
    New-Item -ItemType Junction -Path $escapeNative -Target (Join-Path $root 'nativecommon\native') | Out-Null
    Write-Fixture 'nativea\vo4.toml' $aManifest.Replace('native/code.a', 'external/code.a')
    Require-Failure (Run-Build 'nativeapp') 'must name a file inside the package'
    [IO.Directory]::Delete($escapeNative)
    Write-Fixture 'nativea\vo4.toml' $aManifest
    Write-Fixture 'nativeb\vo4.toml' $bManifest.Replace("libraries = ['native/code.a']", 'libraries = []')
    Require-Failure (Run-Build 'nativeapp') 'no explicitly supplied native library provides'
    Write-Fixture 'nativeb\vo4.toml' $bManifest
    Copy-Item -LiteralPath (Join-Path $root 'nativea\native\code.a') -Destination (Join-Path $root 'nativea\native\duplicate.a')
    Write-Fixture 'nativea\vo4.toml' $aManifest.Replace("libraries = ['native/code.a']", "libraries = ['native/code.a', 'native/duplicate.a']")
    Require-Failure (Run-Build 'nativeapp') 'multiple explicitly supplied native libraries'
    Write-Fixture 'nativea\vo4.toml' $aManifest

    Write-Fixture 'nativedll\vo4.toml' "[package]`nname = 'nativedll'`nkind = 'application'`n[native]`nheaders = ['native/api.h']`nlibraries = ['native/api.dll']`n"
    Write-Fixture 'nativedll\src\nativedll\main.vo4' 'module nativedll; extern "C" int64 native_dll(cstring v_text); extern "C" int64 native_buffer(nativebuffer v_data); extern "C" int64 native_readback(const nativebuffer v_data); extern "C" c_size_t native_count(c_int v_n); extern "C" NativePtr native_acquire(); extern "C" void native_release(NativePtr v_handle); extern "C" int64 native_resource_use(nativeresource v_handle); extern "C" int64 native_release_count(); void main() { NativeBuffer s_data = new NativeBuffer(1); unsafe { print(native_dll("hello")); print(native_buffer(s_data)); print(native_readback(s_data)); print(native_count(42)); NativeResource s_resource = new NativeResource(native_acquire(), native_release); print(native_resource_use(s_resource)); } unsafe { print(native_release_count()); } print(s_data[0]); }'
    Write-Fixture 'nativedll\native\api.h' "#include <stdint.h>`n#include <stddef.h>`nint64_t native_dll(const char *);`nint64_t native_buffer(void *);`nint64_t native_readback(const void *);`nsize_t native_count(int);`nvoid *native_acquire(void);`nvoid native_release(void *);`nint64_t native_resource_use(void *);`nint64_t native_release_count(void);`n"
    Write-Fixture 'nativedll\native\api.c' '#include <stdint.h>
#include <string.h>
#include <stdlib.h>
static int releases;
__declspec(dllexport) int64_t native_dll(const char *text) { return strlen(text); }
__declspec(dllexport) int64_t native_buffer(void *data) { *(unsigned char *)data = 66; return 1; }
__declspec(dllexport) int64_t native_readback(const void *data) { return *(const unsigned char *)data; }
__declspec(dllexport) size_t native_count(int value) { return (size_t)value; }
__declspec(dllexport) void *native_acquire(void) { return malloc(1); }
__declspec(dllexport) void native_release(void *handle) { releases++; free(handle); }
__declspec(dllexport) int64_t native_resource_use(void *handle) { return handle ? 77 : -1; }
__declspec(dllexport) int64_t native_release_count(void) { return releases; }'
    $dll = Join-Path $root 'nativedll\native\api.dll'
    $ErrorActionPreference = 'Continue'
    $dllOutput = & $tcc '-shared' '-o' $dll (Join-Path $root 'nativedll\native\api.c') 2>&1
    $dllStatus = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($dllStatus -ne 0) { throw "DLL fixture failed: $dllOutput" }
    $result = Run-Build 'nativedll'
    $dllExe = Join-Path $root 'nativedll\build\nativedll.exe'
    $deployedDll = Join-Path $root 'nativedll\build\api.dll'
    if ($result.Status -ne 0 -or (Test-Path -LiteralPath $deployedDll)) {
        throw "DLL package build or manual deployment failed: $($result.Text)"
    }
    Copy-Item -LiteralPath $dll -Destination $deployedDll
    if (((& $dllExe) -join "`n") -cne "5`n1`n66`n42`n77`n1`n66") { throw 'DLL package returned unexpected output' }
    Write-Output 'PASS package builds and failure handling'
} finally {
    Remove-Item -LiteralPath $root -Recurse -Force
}
