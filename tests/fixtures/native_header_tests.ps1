param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) 'native-header-tests'
$nested = Join-Path $dir ('headers ' + [char]0x5934)
$source = Join-Path $dir 'program.vo4'
$output = Join-Path $dir 'program.c'
$object = Join-Path $dir 'program.o'
$exe = Join-Path $dir 'program.exe'
$provider = Join-Path $dir 'provider.c'
$providerObject = Join-Path $dir 'provider.o'
$library = Join-Path $dir 'provider.a'
$header = Join-Path $nested 'api.h'
$secondHeader = Join-Path $nested 'extra.h'
$declaration = 'extern "C" int64 add(int64 v_a, int64 v_b); void main() { unsafe { print(add(1, 2)); } }'
$cases = @(
    @{ Name = 'absent'; Header = '#include <stdint.h>'; Error = 'C header declaration validation failed' },
    @{ Name = 'result'; Header = '#include <stdint.h>' + "`n" + 'double add(int64_t, int64_t);'; Error = 'C header signature validation failed' },
    @{ Name = 'argument'; Header = '#include <stdint.h>' + "`n" + 'int64_t add(int64_t, double);'; Error = 'C header signature validation failed' },
    @{ Name = 'arity'; Header = '#include <stdint.h>' + "`n" + 'int64_t add(int64_t);'; Error = 'C header signature validation failed' },
    @{ Name = 'unprototyped'; Header = '#include <stdint.h>' + "`n" + 'int64_t add();'; Error = 'must have a fixed-arity prototype' },
    @{ Name = 'variadic'; Header = '#include <stdint.h>' + "`n" + 'int64_t add(int64_t, ...);'; Error = 'C header signature validation failed' },
    @{ Name = 'variable'; Header = '#include <stdint.h>' + "`n" + 'extern int64_t add;'; Error = 'C header signature validation failed' },
    @{ Name = 'static'; Header = '#include <stdint.h>' + "`n" + 'static int64_t add(int64_t, int64_t);'; Error = 'C header signature validation failed' },
    @{ Name = 'inline'; Header = '#include <stdint.h>' + "`n" + 'static inline int64_t add(int64_t a, int64_t b) { return a + b; }'; Error = 'C header external linkage validation failed' },
    @{ Name = 'definition'; Header = '#include <stdint.h>' + "`n" + 'int64_t add(int64_t a, int64_t b) { return a + b; }'; Error = 'C header external linkage validation failed' },
    @{ Name = 'macro'; Header = '#include <stdint.h>' + "`n" + '#define add(a,b) ((a)+(b))'; Error = 'C header declaration validation failed' }
)

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    New-Item -ItemType Directory -Path $nested | Out-Null
    [IO.File]::WriteAllText($source, $declaration)
    foreach ($case in $cases) {
        [IO.File]::WriteAllText($header, $case.Header)
        [IO.File]::WriteAllText($output, 'preserve')
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Header test '$($case.Name)' expected '$($case.Error)': $($result.Text)"
        }
        if ([IO.File]::ReadAllText($output) -cne 'preserve') {
            throw "Header test '$($case.Name)' modified the output on failure"
        }
    }
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t malloc(int64_t);")
    [IO.File]::WriteAllText($source, 'extern "C" int64 malloc(int64 v_x); void main() { unsafe { print(malloc(1)); } }')
    [IO.File]::WriteAllText($output, 'preserve')
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('generated C compile-only validation failed') -or
        [IO.File]::ReadAllText($output) -cne 'preserve') {
        throw "Generated C compile-only failure was not preserved: $($result.Text)"
    }

    [IO.File]::WriteAllText($header, "#include <stdint.h>`n#include `"extra.h`"`n__declspec(dllimport) int64_t add(int64_t, int64_t);")
    [IO.File]::WriteAllText($secondHeader, "#include <stdint.h>`ndouble twice(double);`nfloat half(float);`nint64_t subtract(int64_t, int64_t);`nvoid notify(void);")
    [IO.File]::WriteAllText($source, 'extern "C" int64 add(int64 v_a, int64 v_b); extern "C" int64 subtract(int64 v_a, int64 v_b); extern "C" float64 twice(float64 v_x); extern "C" float32 half(float32 v_x); extern "C" void notify(); class Counter { static int64 v_n = 0; static int64 next() { Counter.v_n = Counter.v_n + 1; return Counter.v_n; } } void main() { unsafe { print(add(1, 2)); print(subtract(Counter.next(), Counter.next())); print(twice(2.0)); print(half(3.0)); notify(); } }')
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--emit-c', '--c-header', $secondHeader, $source, $output)
    if ($result.Status -ne 0) { throw "Valid headers failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-std=c99', '-c', '-o', $object, $output)
    if ($result.Status -ne 0) { throw "Generated C did not compile: $($result.Text)" }
    [IO.File]::WriteAllText($provider, '#include <stdint.h>' + "`n" + 'int64_t add(int64_t a, int64_t b) { return a + b; } int64_t subtract(int64_t a, int64_t b) { return a - b; } double twice(double x) { return 2 * x; } float half(float x) { return x / 2; } void notify(void) {}')
    $result = Invoke-Captured $Tcc @('-std=c99', '-c', '-o', $providerObject, $provider)
    if ($result.Status -ne 0) { throw "Native test object failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-ar', 'rcs', $library, $providerObject)
    if ($result.Status -ne 0) { throw "Native test archive failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-o', $exe, $output, $library)
    if ($result.Status -ne 0) { throw "Generated C did not link with a native archive: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne "3`n-1`n4`n1.5") {
        throw "Generated C produced unexpected output: $($result.Text)"
    }
    [IO.File]::WriteAllText($exe, 'previous executable')
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $library, $source)
    if ($result.Status -ne 0) { throw "Native executable build failed: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne "3`n-1`n4`n1.5") {
        throw "Native executable produced unexpected output: $($result.Text)"
    }
    [IO.File]::WriteAllText($source, 'void main() {}')
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', (Join-Path $nested 'missing.h'), $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('could not read supplied C header')) {
        throw "Missing explicitly supplied header was not rejected: $($result.Text)"
    }
    Write-Output "PASS native header validation ($($cases.Count) rejection cases)"
} finally {
    foreach ($path in @($source, $output, $object, $exe, $provider, $providerObject, $library, $header, $secondHeader)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    if (Test-Path -LiteralPath $nested) { Remove-Item -LiteralPath $nested }
    Remove-Item -LiteralPath $dir
}
