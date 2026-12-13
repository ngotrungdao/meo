param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) 'native-buffer-tests'
$source = Join-Path $dir 'program.vo4'
$output = Join-Path $dir 'program.c'
$exe = Join-Path $dir 'program.exe'
$header = Join-Path $dir 'api.h'
$provider = Join-Path $dir 'api.c'
$object = Join-Path $dir 'api.o'
$archive = Join-Path $dir 'api.a'
$probe = Join-Path $dir 'allocation.exe'
$probes = @($probe)

function Require-Tcc($arguments) {
    $result = Invoke-Captured $Tcc $arguments
    if ($result.Status -ne 0) { throw "TCC buffer fixture failed: $($result.Text)" }
}

$program = @'
extern "C" int64 native_fill(nativebuffer v_data, int64 v_length);
extern "C" int64 native_zero(nativebuffer v_data, int64 v_length);
extern "C" int64 native_sum(const nativebuffer v_data, int64 v_length);
extern "C" int64 native_alias(nativebuffer v_mutable, const nativebuffer v_readonly);
exception Problem { int64 v_code; }
int64 throwing() { throw Problem(7); }
int64 byteIndex() { print(10); return 0; }
int64 byteValue() { print(11); return 42; }
int64 newSize() { print(12); return 5; }
void temporaryBuffer() {
    NativeBuffer s_temporary = new NativeBuffer(2);
    s_temporary[0] = 4;
    throw Problem(9);
}
void main() {
    NativeBuffer s_bytes = new NativeBuffer(3);
    print(s_bytes.count());
    print(s_bytes[0] + s_bytes[1] + s_bytes[2]);
    s_bytes[0] = 255;
    s_bytes[1] = 1;
    print(s_bytes[0] + s_bytes[1]);
    s_bytes[byteIndex()] = byteValue();
    print(s_bytes[0]);
    unsafe { print(native_fill(s_bytes, s_bytes.count())); }
    print(s_bytes[0]);
    print(s_bytes[1]);
    print(s_bytes[2]);
    unsafe { print(native_sum(s_bytes, s_bytes.count())); }
    unsafe { print(native_alias(s_bytes, s_bytes)); }
    print(s_bytes[0] + s_bytes[1] + s_bytes[2]);
    NativeBuffer s_empty = new NativeBuffer(0);
    unsafe { print(native_zero(s_empty, s_empty.count())); }
    unsafe { print(native_sum(s_empty, s_empty.count())); }
    unsafe { print(native_alias(s_bytes, s_empty)); }
    try {
        unsafe { native_fill(s_bytes, throwing()); }
    } catch (Problem v_problem) {
        print(v_problem.v_code);
    }
    try { unsafe { native_sum(s_bytes, throwing()); } }
    catch (Problem v_sumProblem) { print(v_sumProblem.v_code); }
    try { temporaryBuffer(); }
    catch (Problem v_otherProblem) { print(v_otherProblem.v_code); }
    s_bytes.resize(newSize());
    print(s_bytes.count());
    print(s_bytes[0]); print(s_bytes[2]); print(s_bytes[3]); print(s_bytes[4]);
    s_bytes.resize(1);
    print(s_bytes.count()); print(s_bytes[0]);
    s_bytes.resize(3);
    print(s_bytes[0]); print(s_bytes[1]); print(s_bytes[2]);
    try { s_bytes.resize(throwing()); }
    catch (Problem v_resizeProblem) { print(v_resizeProblem.v_code); }
    print(s_bytes.count()); print(s_bytes[0]);
    s_bytes.resize(0);
    print(s_bytes.count());
    unsafe { print(native_zero(s_bytes, s_bytes.count())); }
    s_bytes.resize(0);
    s_bytes.resize(2);
    print(s_bytes[0] + s_bytes[1]);
}
'@
$expected = "3`n0`n256`n10`n11`n42`n3`n65`n0`n255`n320`n1`n320`n1`n0`n0`n7`n7`n9`n12`n5`n65`n255`n0`n0`n1`n65`n65`n0`n0`n7`n3`n65`n0`n1`n0"
$headerText = @'
#include <stdint.h>
int64_t native_fill(void *, int64_t);
int64_t native_zero(void *, int64_t);
int64_t native_sum(const void *, int64_t);
int64_t native_alias(void *, const void *);
'@
$providerText = @'
#include <stdint.h>
int64_t native_fill(void *buffer, int64_t length) {
    unsigned char *bytes = buffer;
    if (length != 3) return -1;
    bytes[0] = 65;
    bytes[1] = 0;
    bytes[2] = 255;
    return length;
}
int64_t native_zero(void *buffer, int64_t length) { return buffer != 0 && length == 0; }
int64_t native_sum(const void *buffer, int64_t length) {
    const unsigned char *bytes = buffer;
    int64_t sum = 0;
    if (!buffer || length < 0 || length > 3) return -1;
    for (int64_t i = 0; i < length; i++) sum += bytes[i];
    return sum;
}
int64_t native_alias(void *mutable, const void *readonly) { return mutable == readonly; }
'@

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    [IO.File]::WriteAllText($source, $program)
    [IO.File]::WriteAllText($header, $headerText)
    [IO.File]::WriteAllText($provider, $providerText)
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $archive, $object)
    $result = Invoke-Captured $Compiler @('--c-header', $header, '--native-lib', $archive, $source)
    if ($result.Status -ne 0) { throw "Buffer executable failed to build: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "Buffer executable returned unexpected output: $($result.Text)"
    }
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Buffer C emission failed: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    $result = Invoke-Captured $probe @()
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "Buffer allocation probe failed: $($result.Text)"
    }
    for ($failure = 1; $failure -le 32; $failure++) {
        $result = Invoke-Captured $probe @("$failure")
        if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
        if ($result.Status -ne 1 -or $result.Text -notmatch '(?m)^VO4 (object allocation|native buffer allocation|exception storage) failed$') {
            throw "Buffer allocation failure $failure was not cleaned up: $($result.Text)"
        }
    }
    if ($failure -gt 32) { throw 'Buffer allocation failure sweep exceeded its limit' }

    [IO.File]::WriteAllText($source, 'int64 const() { return 5; } void main() { print(const()); }')
    $result = Invoke-Captured $Compiler @($source)
    if ($result.Status -ne 0) { throw "Contextual const identifier failed to compile: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 0 -or $result.Text -cne '5') {
        throw "Contextual const identifier changed behavior: $($result.Text)"
    }

    $cases = @(
        @{ Source = 'void main() { NativeBuffer w_buffer; }'; Error = 'only as a strong local' },
        @{ Source = 'class Holder { NativeBuffer e_buffer; } void main() {}'; Error = 'only as a strong local' },
        @{ Source = 'class Holder { static NativeBuffer s_buffer = new NativeBuffer(1); } void main() {}'; Error = 'only as a strong local' },
        @{ Source = 'void f(NativeBuffer w_buffer) {} void main() {}'; Error = 'only as a strong local' },
        @{ Source = 'extern "C" nativebuffer native_fill(); void main() {}'; Error = 'external result type must be' },
        @{ Source = 'extern "C" const nativebuffer native_fill(); void main() {}'; Error = 'external result type must be' },
        @{ Source = 'extern "C" int64 native_sum(const int64 v_data); void main() {}'; Error = "expected 'nativebuffer'" },
        @{ Source = 'void main() { const nativebuffer v_value; }'; Error = 'expected an identifier' },
        @{ Source = 'void main() { nativebuffer v_value; }'; Error = 'expected an identifier' },
        @{ Source = 'extern "C" int64 native_fill(nativebuffer v_data, int64 v_length); void main() { unsafe { native_fill(null, 0); } }'; Error = 'requires a strong NativeBuffer local' },
        @{ Source = 'extern "C" int64 native_fill(nativebuffer v_data, int64 v_length); void main() { NativePtr v_pointer; unsafe { native_fill(v_pointer, 0); } }'; Error = 'requires a strong NativeBuffer local' },
        @{ Source = 'extern "C" int64 native_sum(const nativebuffer v_data, int64 v_length); void main() { unsafe { native_sum(null, 0); } }'; Error = 'const nativebuffer argument requires a strong NativeBuffer local' },
        @{ Source = 'extern "C" int64 native_sum(const nativebuffer v_data, int64 v_length); void main() { NativePtr v_pointer; unsafe { native_sum(v_pointer, 0); } }'; Error = 'const nativebuffer argument requires a strong NativeBuffer local' },
        @{ Source = 'extern "C" int64 native_sum(const nativebuffer v_data, int64 v_length); void main() { NativeBuffer s_buffer = new NativeBuffer(1); native_sum(s_buffer, 1); }'; Error = 'requires an unsafe block' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(); }'; Error = 'expects one positional size' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer.add(1); }'; Error = 'supports only count()' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer.resize(); }'; Error = 'expects one positional size' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer.resize(1, 2); }'; Error = 'expects one positional size' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer.resize("bad"); }'; Error = 'expected int64' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(1); NativePtr v_pointer = s_buffer; }'; Error = 'can only be used for field access' },
        @{ Source = 'void main() { NativeBuffer s_buffer = new NativeBuffer(1); for (int64 v_byte in s_buffer) {} }'; Error = 'NativeBuffer iteration is not supported' },
        @{ Source = 'alias Check = int64 Function(); void main() { NativeBuffer s_buffer = new NativeBuffer(1); Check s_check = () { return s_buffer[0]; }; }'; Error = 'closure cannot capture strong owner' }
    )
    foreach ($case in $cases) {
        [IO.File]::WriteAllText($source, $case.Source)
        [IO.File]::WriteAllText($output, 'preserved')
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error) -or
            [IO.File]::ReadAllText($output) -cne 'preserved') {
            throw "Expected buffer rejection '$($case.Error)': $($result.Text)"
        }
    }
    $faults = @(
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(-1);'; Error = 'size out of range' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(1); s_buffer.resize(-1);'; Error = 'size out of range' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(1); s_buffer.resize(0); print(s_buffer[0]);'; Error = 'index out of bounds' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(0); print(s_buffer[0]);'; Error = 'index out of bounds' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(1); print(s_buffer[-1]);'; Error = 'index out of bounds' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[1] = 1;'; Error = 'index out of bounds' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[0] = -1;'; Error = 'byte out of range' },
        @{ Code = 'NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[0] = 256;'; Error = 'byte out of range' }
    )
    $faultNumber = 0
    foreach ($fault in $faults) {
        $faultNumber++
        $probe = Join-Path $dir "fault-$faultNumber.exe"
        $probes += $probe
        [IO.File]::WriteAllText($source, "void main() { $($fault.Code) }")
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -ne 0) { throw "Buffer fault fixture failed to compile: $($result.Text)" }
        Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                      (Join-Path $PSScriptRoot 'allocation_probe.c'))
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 1 -or !$result.Text.Contains($fault.Error)) {
            throw "Expected buffer runtime failure '$($fault.Error)': $($result.Text)"
        }
    }
    [IO.File]::WriteAllText($source, 'int64 sideEffect() { print(99); return 1; } void main() { NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[1] = sideEffect(); }')
    $result = Invoke-Captured $Compiler @($source)
    if ($result.Status -ne 0) { throw "Buffer evaluation fixture failed to compile: $($result.Text)" }
    $result = Invoke-Captured $exe @()
    if ($result.Status -ne 1 -or $result.Text.Contains('99') -or !$result.Text.Contains('index out of bounds')) {
        throw "Buffer bounds check did not precede the value expression: $($result.Text)"
    }
    [IO.File]::WriteAllText($source, 'extern "C" int64 native_fill(nativebuffer v_data, int64 v_length); void main() { NativeBuffer s_buffer = new NativeBuffer(1); unsafe { native_fill(s_buffer, 1); } }')
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t native_fill(const void *, int64_t);`n")
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Const buffer header mismatch was not rejected: $($result.Text)"
    }
    [IO.File]::WriteAllText($source, 'extern "C" int64 native_fill(const nativebuffer v_data, int64 v_length); void main() { NativeBuffer s_buffer = new NativeBuffer(1); unsafe { native_fill(s_buffer, 1); } }')
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t native_fill(void *, int64_t);`n")
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Mutable header for const buffer was not rejected: $($result.Text)"
    }
    Write-Output "PASS native buffers (including $($failure - 1) allocation failures)"
} finally {
    foreach ($path in (@($source, $output, $exe, $header, $provider, $object, $archive) + $probes)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    Remove-Item -LiteralPath $dir
}
