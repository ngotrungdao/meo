param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) 'native-resource-tests'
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
    if ($result.Status -ne 0) { throw "TCC resource fixture failed: $($result.Text)" }
}
function Require-Balanced {
    $events = if (Test-Path -LiteralPath $marker) { [IO.File]::ReadAllText($marker) } else { '' }
    $open = 0
    foreach ($event in $events.ToCharArray()) {
        if ($event -ceq 'O') { $open++ }
        elseif ($event -ceq 'C') { $open--; if ($open -lt 0) { throw "Duplicate native release: $events" } }
        elseif ($event -cne 'U' -and $event -cne 'N') { throw "Invalid native event: $events" }
    }
    if ($open -ne 0) { throw "Native resource leaked: $events" }
    if (Test-Path -LiteralPath $marker) { Remove-Item -LiteralPath $marker }
    return $events
}

$declarations = @'
extern "C" NativePtr native_open(cstring v_name, int64 v_mode);
extern "C" void native_close(NativePtr v_handle);
extern "C" int64 native_use(nativeresource v_handle);
'@
$program = $declarations + @'
exception Problem { int64 v_code; }
int64 throwing() { throw Problem(7); }
void early() {
    unsafe { NativeResource s_resource = new NativeResource(native_open("early", 1), native_close); return; }
}
void thrown() {
    unsafe { NativeResource s_resource = new NativeResource(native_open("throw", 1), native_close); throw Problem(8); }
}
void factoryArgThrows() {
    unsafe { NativeResource s_resource = new NativeResource(native_open("argument", throwing()), native_close); }
}
void looping() {
    int64 v_index = 0;
    while (v_index < 2) {
        unsafe {
            NativeResource s_resource = new NativeResource(native_open("loop", 1), native_close);
            v_index = v_index + 1;
            if (v_index == 1) { continue; }
            break;
        }
    }
}
void main() {
    unsafe {
        NativeResource s_resource = new NativeResource(native_open("main", 1), native_close);
        print(s_resource.isOpen());
        print(native_use(s_resource));
        s_resource.close();
        s_resource.close();
        print(s_resource.isOpen());
        NativeResource s_null = new NativeResource(native_open("null", 0), native_close);
        print(s_null.isOpen());
        s_null.close();
    }
    early();
    try { thrown(); } catch (Problem v_problem) { print(v_problem.v_code); }
    try { factoryArgThrows(); } catch (Problem v_argProblem) { print(v_argProblem.v_code); }
    looping();
}
'@
$headerText = @'
#include <stdint.h>
void *native_open(const char *, int64_t);
void native_close(void *);
int64_t native_use(void *);
'@
$providerText = @'
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
static void *live[64];
static void mark(int event) {
    FILE *file = fopen("calls", "ab");
    if (!file || fputc(event, file) == EOF || fclose(file)) abort();
}
void *native_open(const char *name, int64_t mode) {
    (void)name;
    if (!mode) { mark('N'); return NULL; }
    void *handle = malloc(1);
    if (!handle) abort();
    int slot = 0;
    while (slot < 64 && live[slot]) slot++;
    if (slot == 64) abort();
    live[slot] = handle;
    mark('O');
    return handle;
}
void native_close(void *handle) {
    int slot = 0;
    while (slot < 64 && live[slot] != handle) slot++;
    if (slot == 64) abort();
    live[slot] = NULL;
    mark('C');
    free(handle);
}
int64_t native_use(void *handle) { if (!handle) abort(); mark('U'); return 42; }
'@

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    [IO.File]::WriteAllText($header, $headerText)
    [IO.File]::WriteAllText($provider, $providerText)
    [IO.File]::WriteAllText($source, $program)
    Require-Tcc @('-c', '-o', $object, $provider)
    Require-Tcc @('-ar', 'rcs', $archive, $object)
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Resource fixture failed to compile: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        $events = Require-Balanced
        if ($result.Status -ne 0 -or $result.Text -cne "true`n42`nfalse`nfalse`n8`n7" -or $events -cne 'OUCNOCOCOCOC') {
            throw "Resource lifetime fixture failed ($events): $($result.Text)"
        }
        for ($failure = 1; $failure -le 64; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            $events = Require-Balanced
            if ($result.Status -eq 0 -and $result.Text -ceq "true`n42`nfalse`nfalse`n8`n7") { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (object allocation|string allocation|native string allocation|exception storage|out of memory)') {
                throw "Resource failure $failure did not clean up ($events): $($result.Text)"
            }
        }
        if ($failure -gt 64) { throw 'Resource allocation failure sweep exceeded its limit' }
    } finally { Pop-Location }

    $fault = $declarations + ' void main() { unsafe { NativeResource s_resource = new NativeResource(native_open("x", 1), native_close); s_resource.close(); print(native_use(s_resource)); } }'
    $probe = Join-Path $dir 'closed.exe'
    $probes += $probe
    [IO.File]::WriteAllText($source, $fault)
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Closed resource fixture failed to compile: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    Push-Location $dir
    try { $result = Invoke-Captured $probe @(); $events = Require-Balanced } finally { Pop-Location }
    if ($result.Status -ne 1 -or !$result.Text.Contains('native resource is closed') -or $events -cne 'OC') {
        throw "Closed resource use was not rejected ($events): $($result.Text)"
    }

    $fault = $declarations + ' void main() { unsafe { NativeResource s_resource = new NativeResource(native_open("x", 1), native_close); NativeBuffer s_buffer = new NativeBuffer(1); print(s_buffer[1]); } }'
    $probe = Join-Path $dir 'fault.exe'
    $probes += $probe
    [IO.File]::WriteAllText($source, $fault)
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -ne 0) { throw "Resource runtime fault fixture failed to compile: $($result.Text)" }
    Require-Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                  (Join-Path $PSScriptRoot 'allocation_probe.c'), $archive)
    Push-Location $dir
    try { $result = Invoke-Captured $probe @(); $events = Require-Balanced } finally { Pop-Location }
    if ($result.Status -ne 1 -or !$result.Text.Contains('index out of bounds') -or $events -cne 'OC') {
        throw "Resource was not released on runtime failure ($events): $($result.Text)"
    }

    $cases = @(
        @{ Source = 'class Holder { NativeResource e_r; } void main() {}'; Error = 'only as a strong local' },
        @{ Source = 'void main() { NativeResource w_r; }'; Error = 'only as a strong local' },
        @{ Source = $declarations + ' void main() { NativeResource s_r = new NativeResource(native_open("x", 1), native_close); }'; Error = 'requires an unsafe block' },
        @{ Source = $declarations + ' void main() { unsafe { NativeResource s_r = new NativeResource(null, native_close); } }'; Error = 'direct external factory call' },
        @{ Source = $declarations + ' void main() { unsafe { NativeResource s_r = new NativeResource(native_open("x", 1), native_use); } }'; Error = 'release function' },
        @{ Source = $declarations + ' void main() { unsafe { NativeResource s_r = new NativeResource(native_use(null), native_close); } }'; Error = 'direct external factory call' },
        @{ Source = $declarations + ' void main() { unsafe { native_use(null); } }'; Error = 'strong NativeResource local' },
        @{ Source = $declarations + ' void main() { unsafe { NativeResource s_r = new NativeResource(native_open("x", 1), native_close); print(s_r[0]); } }'; Error = 'does not support indexing' },
        @{ Source = $declarations + ' void main() { unsafe { NativeResource s_r = new NativeResource(native_open("x", 1), native_close); native_use(s_r); } native_use(null); }'; Error = 'requires an unsafe block' },
        @{ Source = 'void f(NativeResource w_r) {} void main() {}'; Error = 'only as a strong local' },
        @{ Source = 'class Holder { static NativeResource s_r = new NativeResource(); } void main() {}'; Error = 'only as a strong local' },
        @{ Source = $declarations + ' alias Check = bool Function(); void main() { unsafe { NativeResource s_r = new NativeResource(native_open("x", 1), native_close); Check s_check = () { return s_r.isOpen(); }; } }'; Error = 'closure cannot capture strong owner' }
    )
    foreach ($case in $cases) {
        [IO.File]::WriteAllText($source, $case.Source)
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Expected resource rejection '$($case.Error)': $($result.Text)"
        }
    }
    [IO.File]::WriteAllText($source, $program)
    [IO.File]::WriteAllText($header, $headerText.Replace('int64_t native_use(void *);', 'int64_t native_use(const void *);'))
    $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    if ($result.Status -eq 0 -or !$result.Text.Contains('C header signature validation failed')) {
        throw "Resource header mismatch was not rejected: $($result.Text)"
    }
    Write-Output "PASS native resources (including $($failure - 1) allocation failures)"
} finally {
    foreach ($path in (@($source, $output, $header, $provider, $object, $archive, $marker) + $probes)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    Remove-Item -LiteralPath $dir
}
