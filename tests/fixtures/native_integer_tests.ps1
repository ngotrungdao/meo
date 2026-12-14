param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) 'native-integer-tests'
$source = Join-Path $dir 'program.vo4'
$output = Join-Path $dir 'program.c'
$header = Join-Path $dir 'api.h'
$provider = Join-Path $dir 'api.c'
$object = Join-Path $dir 'api.o'
$archive = Join-Path $dir 'api.a'
$probe = Join-Path $dir 'probe.exe'
$probes = @($probe)
$marker = Join-Path $dir 'calls'

function Require-Tcc($arguments) {
    $result = Invoke-Captured $Tcc $arguments
    if ($result.Status -ne 0) { throw "TCC integer fixture failed: $($result.Text)" }
}

$declarations = @'
extern "C" c_int native_int(c_int v_value);
extern "C" c_size_t native_size(c_size_t v_value);
extern "C" c_int native_combine(c_int v_left, c_size_t v_right);
extern "C" void native_guard(cstring v_text, c_int v_number, c_size_t v_size);
extern "C" c_size_t native_overflow();
'@
$headerText = @'
#include <stddef.h>
int native_int(int);
size_t native_size(size_t);
int native_combine(int, size_t);
void native_guard(const char *, int, size_t);
size_t native_overflow(void);
'@
$providerText = @'
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static void mark(void) {
    FILE *file = fopen("calls", "ab");
    if (!file) abort();
    fputc('x', file);
    fclose(file);
}
int native_int(int value) { return value; }
size_t native_size(size_t value) { return value; }
int native_combine(int left, size_t right) { return left + (int)right; }
void native_guard(const char *text, int number, size_t size) {
    (void)text; (void)number; (void)size;
    mark();
}
size_t native_overflow(void) { mark(); return SIZE_MAX; }
'@

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    [IO.File]::WriteAllText($header, $headerText)
    [IO.File]::WriteAllText($provider, $providerText)
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $archive, $object)
    [IO.File]::WriteAllText($source, $declarations + @'
T identity<T : value>(T v_value) { return v_value; }
int64 ordered(int64 v_value) { print(v_value); return v_value; }
void main() {
    unsafe {
        print(native_int(-2147483648));
        print(native_int(2147483647));
        print(native_int(-1) + 2);
        print(native_size(0));
        print(native_size(9223372036854775807));
        print(identity(native_size(41)) + 1);
        print(native_combine(ordered(2), ordered(3)));
    }
}
'@)
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Integer ABI emission failed: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    $result = Invoke-Captured $probe @()
    $expected = "-2147483648`n2147483647`n1`n0`n9223372036854775807`n42`n2`n3`n5"
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "Integer ABI boundary values failed: $($result.Text)"
    }

    $faults = @(
        @{ Args = '"text", 2147483648, sideEffect()'; Error = 'c_int argument out of range' },
        @{ Args = '"text", -2147483649, sideEffect()'; Error = 'c_int argument out of range' },
        @{ Args = '"text", 1, -1'; Error = 'c_size_t argument out of range' }
    )
    $faultIndex = 0
    foreach ($fault in $faults) {
        $probe = Join-Path $dir ("fault-" + $faultIndex++ + '.exe')
        $probes += $probe
        [IO.File]::WriteAllText($source, $declarations + ' int64 sideEffect() { print(99); return 0; } void main() { NativeBuffer s_buffer = new NativeBuffer(3); unsafe { native_guard(' + $fault.Args + '); } }')
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
        if ($result.Status -ne 0) { throw "Integer argument fault fixture failed: $($result.Text)" }
        Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                      (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
        Push-Location $dir
        try { $result = Invoke-Captured $probe @() } finally { Pop-Location }
        if ($result.Status -ne 1 -or !$result.Text.Contains($fault.Error) -or
            $result.Text.Contains('99') -or (Test-Path -LiteralPath $marker)) {
            throw "Integer conversion did not stop before the native call: $($result.Text)"
        }
    }

    [IO.File]::WriteAllText($source, $declarations + @'
exception Problem { int64 v_code; }
int64 throwing() { throw Problem(7); }
void main() {
    NativeBuffer s_buffer = new NativeBuffer(3);
    try { unsafe { native_guard("text", throwing(), 0); } }
    catch (Problem v_problem) { print(v_problem.v_code); }
}
'@)
    $probe = Join-Path $dir 'exception.exe'
    $probes += $probe
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Integer argument exception fixture failed: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    Push-Location $dir
    try { $result = Invoke-Captured $probe @() } finally { Pop-Location }
    if ($result.Status -ne 0 -or $result.Text -cne '7' -or (Test-Path -LiteralPath $marker)) {
        throw "Integer argument exception did not clean up before the call: $($result.Text)"
    }

    [IO.File]::WriteAllText($source, $declarations + ' void main() { NativeBuffer s_buffer = new NativeBuffer(3); unsafe { print(native_overflow()); } }')
    $probe = Join-Path $dir 'overflow.exe'
    $probes += $probe
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Integer result fault fixture failed: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    Push-Location $dir
    try { $result = Invoke-Captured $probe @() } finally { Pop-Location }
    if ($result.Status -ne 1 -or !$result.Text.Contains('c_size_t result out of range') -or
        !(Test-Path -LiteralPath $marker) -or [IO.File]::ReadAllText($marker) -cne 'x') {
        throw "Integer result overflow was not checked after exactly one call: $($result.Text)"
    }

    [IO.File]::WriteAllText($source, 'extern "C" c_int native_int(c_int v_value); void main() { unsafe { print(native_int(1)); } }')
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t native_int(int);`n")
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Integer ABI header mismatch was not rejected: $($result.Text)"
    }
    [IO.File]::WriteAllText($source, 'extern "C" c_size_t native_size(c_size_t v_value); void main() { unsafe { print(native_size(1)); } }')
    [IO.File]::WriteAllText($header, "#include <stdint.h>`n#include <stddef.h>`nint64_t native_size(size_t);`n")
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Size ABI header mismatch was not rejected: $($result.Text)"
    }
    Write-Output 'PASS checked native integer ABI'
} finally {
    foreach ($path in (@($source, $output, $header, $provider, $object, $archive, $marker) + $probes)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    Remove-Item -LiteralPath $dir
}
