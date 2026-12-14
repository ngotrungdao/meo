param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) 'native-pointer-tests'
$source = Join-Path $dir 'program.vo4'
$output = Join-Path $dir 'program.c'
$exe = Join-Path $dir 'program.exe'
$header = Join-Path $dir 'api.h'
$provider = Join-Path $dir 'api.c'
$object = Join-Path $dir 'api.o'
$archive = Join-Path $dir 'api.a'
$dll = Join-Path $dir 'api.dll'
$dllDef = Join-Path $dir 'api.def'
$probe = Join-Path $dir 'allocation.exe'
$nulProbe = Join-Path $dir 'nul-probe.exe'

function Require-Tcc($arguments) {
    $result = Invoke-Captured $Tcc $arguments
    if ($result.Status -ne 0) { throw "TCC pointer fixture failed: $($result.Text)" }
}

$program = @'
extern "C" NativePtr native_handle(int64 v_present);
extern "C" int64 native_check(NativePtr v_pointer);
extern "C" int64 native_bytes(cstring v_text);
extern "C" int64 native_verify(cstring v_text, int64 v_order);
extern "C" int64 native_calls();
extern "C" int64 native_mutate(cstring v_first, cstring v_second);

exception Problem { int64 v_code; }
int64 throwing() { throw Problem(7); }
NativePtr relay(NativePtr v_pointer) { return v_pointer; }
NativePtr emptyPointer() { return null; }
class Counter {
    static int64 v_n = 0;
    static string first() { Counter.v_n = Counter.v_n + 1; return "caf{accent}"; }
    static int64 next() { Counter.v_n = Counter.v_n + 1; return Counter.v_n; }
}
void main() {
    unsafe {
        NativePtr v_pointer = native_handle(1);
        NativePtr v_empty = native_handle(0);
        NativePtr v_default;
        string v_defaultText;
        print(v_pointer != null);
        print(v_empty == null);
        print(null == v_default);
        print(emptyPointer() == null);
        print(relay(v_pointer) == v_pointer);
        print(native_check(v_pointer));
        print(native_check(null));
        print(native_bytes(""));
        print(native_bytes(v_defaultText));
        print(native_bytes("caf{accent}"));
        print(native_verify(Counter.first(), Counter.next()));
        string v_text = "hello";
        print(native_mutate(v_text, v_text));
        print(v_text);
    }
    try {
        unsafe { native_verify("temporary", throwing()); }
    } catch (Problem v_error) {
        print(v_error.v_code);
    }
    unsafe { print(native_calls()); }
}
'@
$program = $program.Replace('{accent}', [string][char]0x00e9)
$expected = "true`ntrue`ntrue`ntrue`ntrue`n1`n0`n0`n0`n5`n1`n1`nhello`n7`n1"
$headerText = @'
#include <stdint.h>
void *native_handle(int64_t);
int64_t native_check(void *);
int64_t native_bytes(const char *);
int64_t native_verify(const char *, int64_t);
int64_t native_calls(void);
int64_t native_mutate(const char *, const char *);
'@
$providerText = @'
#include <stdint.h>
#include <string.h>
#ifdef VO4_TEST_DLL
#define API __declspec(dllexport)
#else
#define API
#endif
static int token;
static int64_t calls;
API void *native_handle(int64_t present) { return present ? &token : 0; }
API int64_t native_check(void *pointer) { return pointer == &token; }
API int64_t native_bytes(const char *text) { return (int64_t)strlen(text); }
API int64_t native_verify(const char *text, int64_t order) {
    calls++;
    return order == 2 && !strcmp(text, "caf\303\251");
}
API int64_t native_calls(void) { return calls; }
API int64_t native_mutate(const char *first, const char *second) {
    ((char *)first)[0] = 'X';
    return second[0] == 'h';
}
'@

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText($header, $headerText)
    [IO.File]::WriteAllText($provider, $providerText)
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $archive, $object)
    Require-Tcc @('-DVO4_TEST_DLL', '-shared', '-o', $dll, $provider)
    foreach ($library in @($archive, $dll)) {
        $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $library, $source)
        if ($result.Status -ne 0) { throw "Pointer executable failed to build: $($result.Text)" }
        $result = Invoke-Captured $exe @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Pointer executable returned unexpected output: $($result.Text)"
        }
    }

    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Pointer C emission failed: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    $result = Invoke-Captured $probe @()
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "Pointer allocation probe failed: $($result.Text)"
    }
    for ($failure = 1; $failure -le 32; $failure++) {
        $result = Invoke-Captured $probe @("$failure")
        if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
        if ($result.Status -ne 1 -or $result.Text -notmatch '(?m)^VO4 (string allocation|exception storage) failed$') {
            throw "Pointer allocation failure $failure was not cleaned up: $($result.Text)"
        }
    }
    if ($failure -gt 32) { throw 'Pointer allocation failure sweep exceeded its limit' }

    Require-Tcc @('-I', $dir, '-o', $nulProbe,
                  (Join-Path $PSScriptRoot 'native_cstring_probe.c'), $archive)
    $result = Invoke-Captured $nulProbe @()
    if ($result.Status -ne 1 -or $result.Text -cne 'VO4 C string contains NUL') {
        throw "Embedded NUL was not rejected with cleanup: $($result.Text)"
    }

    $cases = @(
        @{ Source = 'extern "C" int64 native_bytes(cstring v_text); void main() { unsafe { native_bytes(1); } }'; Error = 'expected string, got int64' },
        @{ Source = 'extern "C" int64 native_bytes(cstring v_text); void main() { unsafe { native_bytes(null); } }'; Error = 'expected string, got weak reference' },
        @{ Source = 'extern "C" NativePtr native_handle(int64 v_present); void main() { native_handle(1); }'; Error = 'requires an unsafe block' },
        @{ Source = 'extern "C" cstring native_text(); void main() {}'; Error = 'external result type must be' },
        @{ Source = 'void main() { NativePtr v_pointer = 1; }'; Error = 'expected NativePtr, got int64' },
        @{ Source = 'void main() { NativePtr? v_pointer; }'; Error = 'NativePtr is already nullable' },
        @{ Source = 'void main() { NativePtr v_pointer; print(v_pointer < v_pointer); }'; Error = "cannot compare NativePtr" },
        @{ Source = 'class Holder { NativePtr v_pointer; } void main() {}'; Error = 'native pointers cannot be stored in class fields' },
        @{ Source = 'struct Holder { NativePtr v_pointer; } void main() {}'; Error = "struct field 'v_pointer' requires" },
        @{ Source = 'void main() { List<NativePtr> s_list = new List<NativePtr>(); }'; Error = 'native pointers cannot be stored in collections' },
        @{ Source = 'void main() { Map<string, NativePtr> s_map = new Map<string, NativePtr>(); }'; Error = 'native pointers cannot be stored in collections' },
        @{ Source = 'T identity<T : value>(T v_x) { return v_x; } void main() { NativePtr v_pointer; identity<NativePtr>(v_pointer); }'; Error = 'native pointers cannot be used as generic type arguments' },
        @{ Source = 'alias Check = bool Function(); void main() { NativePtr v_pointer = null; Check s_check = () { return v_pointer == null; }; }'; Error = "closure cannot capture native pointer 'v_pointer'" }
    )
    foreach ($case in $cases) {
        [IO.File]::WriteAllText($source, $case.Source)
        [IO.File]::WriteAllText($output, 'preserved')
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error) -or
            [IO.File]::ReadAllText($output) -cne 'preserved') {
            throw "Expected pointer rejection '$($case.Error)': $($result.Text)"
        }
    }

    [IO.File]::WriteAllText($source, 'extern "C" int64 native_bytes(cstring v_text); void main() { unsafe { native_bytes("x"); } }')
    [IO.File]::WriteAllText($header, '#include <stdint.h>' + "`n" + 'int64_t native_bytes(char *);')
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Mutable C-string header was not rejected: $($result.Text)"
    }
    [IO.File]::WriteAllText($source, 'extern "C" int64 native_check(NativePtr v_pointer); void main() { unsafe { native_check(null); } }')
    [IO.File]::WriteAllText($header, '#include <stdint.h>' + "`n" + 'int64_t native_check(int64_t);')
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Native pointer header mismatch was not rejected: $($result.Text)"
    }
    Write-Output "PASS native pointers and C strings (including $($failure - 1) allocation failures)"
} finally {
    foreach ($path in @($source, $output, $exe, $header, $provider, $object, $archive, $dll,
                         $dllDef, $probe, $nulProbe)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    Remove-Item -LiteralPath $dir
}
