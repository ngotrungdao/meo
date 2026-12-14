param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('native-string-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$output = Join-Path $dir 'program.c'
$header = Join-Path $dir 'api.h'
$provider = Join-Path $dir 'api.c'
$object = Join-Path $dir 'api.o'
$archive = Join-Path $dir 'api.a'
$probe = Join-Path $dir 'probe.exe'
$marker = Join-Path $dir 'native_string_events'
New-Item -ItemType Directory -Path $app -Force | Out-Null

function Require-NativeCommand($path, $arguments) {
    $result = Invoke-Captured $path $arguments
    if ($result.Status -ne 0) { throw "Native string command failed: $($result.Text)" }
}
function Require-Balanced {
    $events = if (Test-Path -LiteralPath $marker) { [IO.File]::ReadAllText($marker) } else { '' }
    $live = 0
    foreach ($event in $events.ToCharArray()) {
        if ($event -ceq 'O') { $live++ }
        elseif ($event -ceq 'C') { $live--; if ($live -lt 0) { throw "Double release: $events" } }
        else { throw "Unexpected native event: $events" }
    }
    if ($live -ne 0) { throw "Native string resource leaked: $events" }
    if (Test-Path -LiteralPath $marker) { Remove-Item -LiteralPath $marker }
    return $events
}
function Build-NativeStringProbe($program) {
    $script:probe = Join-Path $dir ('probe-' + [guid]::NewGuid() + '.exe')
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    Require-NativeCommand $Compiler @('--emit-c', '--c-header', $header, $source, $output)
    Require-NativeCommand $Tcc @('-DVO4_RUNTIME_VALIDATE', '-DVO4_EXAMPLE_NATIVE_PROBE',
                                 '-I', $dir, '-o', $probe, (Join-Path $PSScriptRoot 'allocation_probe.c'))
}

$declarations = @'
extern "C" NativePtr native_get(int64 v_mode);
extern "C" void native_release(NativePtr v_pointer);
extern "C" void native_mutate(nativeresource v_resource);
extern "C" int64 native_active();
'@

try {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'native_string_fixture.h') -Destination $header
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'native_string_fixture.c') -Destination $provider
    Require-NativeCommand $Tcc @('-c', '-o', $object, $provider)
    Require-NativeCommand $Tcc @('-ar', 'rcs', $archive, $object)
    $userNative = Join-Path $dir 'native'
    $userBuiltin = Join-Path $dir 'builtin'
    New-Item -ItemType Directory -Path $userNative, $userBuiltin | Out-Null
    [IO.File]::WriteAllText((Join-Path $userNative 'main.vo4'),
        'module native; import builtin.native as built; public exception NativeStringError { int64 v_code; } public int64 value() { return 42; }')
    [IO.File]::WriteAllText((Join-Path $userBuiltin 'main.vo4'),
        'module builtin; public int64 value() { return 1; }')

    $program = @'
module app; import builtin.native as nt; import native as user; import builtin as userbuilt;
exception NativeStringError { int64 v_code; }
'@ + $declarations + @'
exception Problem { int64 v_value; }
int64 failingBound() { throw Problem(17); }
void check(int64 v_mode, int64 v_bound) {
    unsafe {
        NativeResource s_text = new NativeResource(native_get(v_mode), native_release);
        try {
            string v_text = s_text.copyUtf8Z(v_bound);
            print("ok"); print(v_text.byteLength());
        } catch (nt.NativeStringError v_error) {
            print(v_error.v_reason); print(v_error.v_offset);
        }
        print(s_text.isOpen());
    }
}
void main() {
    print(user.value()); print(userbuilt.value());
    check(1, 4); check(1, 3); check(3, 1); check(0, 1);
    check(1, 0); check(1, -1);
    check(5, 3); check(6, 5); check(7, 4); check(8, 4); check(9, 5);
    check(10, 5); check(11, 3); check(12, 2);
    check(13, 4); check(14, 5); check(15, 5); check(16, 2); check(17, 3);
    string v_saved;
    unsafe {
        NativeResource s_text = new NativeResource(native_get(2), native_release);
        v_saved = s_text.copyUtf8Z(6);
        native_mutate(s_text);
        s_text.close();
        try { s_text.copyUtf8Z(0); }
        catch (nt.NativeStringError v_closed) {
            print(v_closed.v_reason); print(v_closed.v_offset);
        }
    }
    print(v_saved == "caf{accent}");
    try {
        unsafe {
            NativeResource s_throw = new NativeResource(native_get(1), native_release);
            s_throw.copyUtf8Z(failingBound());
        }
    } catch (Problem v_problem) { print(v_problem.v_value); }
    unsafe { print(native_active()); }
}
'@
    $program = $program.Replace('{accent}', [string][char]0xE9)
    $results = @(
        'ok','3','true', 'unterminated','3','true', 'ok','0','true', 'closed','-1','false',
        'bound','-1','true', 'bound','-1','true',
        'utf8','0','true', 'utf8','1','true', 'utf8','1','true', 'utf8','0','true',
        'utf8','0','true', 'ok','4','true', 'unterminated','3','true', 'ok','1','true',
        'utf8','0','true', 'utf8','0','true', 'utf8','0','true', 'utf8','0','true', 'ok','1','true'
    )
    $expected = (@('42','1') + $results + @('closed','-1','true','17','0')) -join "`n"
    Build-NativeStringProbe $program
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        $events = Require-Balanced
        if ($result.Status -ne 0 -or $result.Text -cne $expected -or $events.Length -ne 40) {
            throw "Native string probe failed: $($result.Text); events: $events"
        }
    } finally { Pop-Location }

    Require-NativeCommand $Compiler @('--c-header', $header, '--native-lib', $archive, $source)
    Push-Location $dir
    try {
        $result = Invoke-Captured (Join-Path $app 'main.exe') @()
        $events = Require-Balanced
        if ($result.Status -ne 0 -or $result.Text -cne $expected -or $events.Length -ne 40) {
            throw "Native string executable failed: $($result.Text); events: $events"
        }
    } finally { Pop-Location }

    $success = 'module app; import builtin.native as nt;' + $declarations + @'
void main() {
    unsafe {
        NativeResource s_text = new NativeResource(native_get(1), native_release);
        if (s_text.isOpen() == false) { print("null"); return; }
        print(s_text.copyUtf8Z(4));
    }
}
'@
    Build-NativeStringProbe $success
    Push-Location $dir
    try {
        $seenNativeNull = $false
        $seenStringFailure = $false
        for ($failure = 1; $failure -le 32; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            $events = Require-Balanced
            if ($result.Status -eq 0 -and $result.Text -ceq 'abc') { break }
            if ($result.Status -eq 0 -and $result.Text -ceq 'null') {
                $seenNativeNull = $true
            } elseif ($result.Status -eq 1 -and $result.Text -match 'VO4 (object allocation|string allocation) failed') {
                if ($result.Text.Contains('VO4 string allocation failed')) { $seenStringFailure = $true }
            } else {
                throw "Native string allocation failure $failure leaked or failed incorrectly: $($result.Text); $events"
            }
        }
        if ($failure -gt 32 -or !$seenNativeNull -or !$seenStringFailure) {
            throw 'Native string success allocation sweep did not exercise the required failures'
        }
    } finally { Pop-Location }

    $errorProgram = 'module app; import builtin.native as nt;' + $declarations + @'
void main() {
    unsafe {
        NativeResource s_text = new NativeResource(native_get(5), native_release);
        if (s_text.isOpen() == false) { print("null"); return; }
        try { s_text.copyUtf8Z(3); }
        catch (nt.NativeStringError v_error) { print(v_error.v_reason); print(s_text.isOpen()); }
    }
}
'@
    Build-NativeStringProbe $errorProgram
    Push-Location $dir
    try {
        $exceptionFailures = 0
        for ($failure = 1; $failure -le 32; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            $events = Require-Balanced
            if ($result.Status -eq 0 -and $result.Text -ceq "utf8`ntrue") { break }
            if ($result.Status -eq 0 -and $result.Text -ceq 'null') { continue }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (object allocation|exception storage) failed') {
                throw "Native string exception allocation failure $failure was not cleaned up: $($result.Text); $events"
            }
            if ($result.Text.Contains('VO4 exception storage failed')) { $exceptionFailures++ }
        }
        if ($failure -gt 32 -or $exceptionFailures -lt 2) {
            throw 'Native string exception allocation sweep missed exception-storage failures'
        }
    } finally { Pop-Location }

    $noImport = $declarations + @'
void main() {
    unsafe {
        NativeResource s_text = new NativeResource(native_get(1), native_release);
        print(s_text.copyUtf8Z(4));
    }
}
'@
    Build-NativeStringProbe $noImport
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        $events = Require-Balanced
        if ($result.Status -ne 0 -or $result.Text -cne 'abc') {
            throw "Native string conversion without explicit error import failed: $($result.Text); $events"
        }
    } finally { Pop-Location }

    $generic = $declarations + @'
string inferred<T : value>(T v_unused) {
    unsafe {
        NativeResource s_text = new NativeResource(native_get(1), native_release);
        return `value:${s_text.copyUtf8Z(4)}`;
    }
}
string explicit<T : value>(T v_unused) {
    unsafe {
        NativeResource s_text = new NativeResource(native_get(1), native_release);
        return s_text.copyUtf8Z(4);
    }
}
struct Counter { int64 copyUtf8Z(int64 v_value) { return v_value + 1; } }
void main() { Counter v_counter; print(inferred(1)); print(explicit<int64>(1)); print(v_counter.copyUtf8Z(41)); }
'@
    Build-NativeStringProbe $generic
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        $events = Require-Balanced
        if ($result.Status -ne 0 -or $result.Text -cne "value:abc`nabc`n42") {
            throw "Generic native string conversion failed: $($result.Text); $events"
        }
    } finally { Pop-Location }

    $package = Join-Path $dir 'package'
    $packageApp = Join-Path $package 'src\app'
    $packageNative = Join-Path $package 'src\native'
    $packageLib = Join-Path $package 'native'
    New-Item -ItemType Directory -Path $packageApp, $packageNative, $packageLib -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $package 'vo4.toml'),
        "[package]`nname = 'app'`nkind = 'application'`n[native]`nheaders = ['native/api.h']`nlibraries = ['native/api.a']`n")
    Copy-Item -LiteralPath $header -Destination (Join-Path $packageLib 'api.h')
    Copy-Item -LiteralPath $archive -Destination (Join-Path $packageLib 'api.a')
    Copy-Item -LiteralPath (Join-Path $userNative 'main.vo4') -Destination (Join-Path $packageNative 'main.vo4')
    [IO.File]::WriteAllText((Join-Path $packageApp 'main.vo4'), @'
module app; import builtin.native { NativeStringError }; import native as user;
extern "C" NativePtr native_get(int64 v_mode);
extern "C" void native_release(NativePtr v_pointer);
void main() {
    print(user.value());
    unsafe {
        NativeResource s_text = new NativeResource(native_get(1), native_release);
        try { print(s_text.copyUtf8Z(4)); }
        catch (NativeStringError v_error) { print(v_error.v_reason); }
    }
}
'@)
    Push-Location $package
    try { Require-NativeCommand $Compiler @('build') } finally { Pop-Location }
    Push-Location $dir
    try {
        $result = Invoke-Captured (Join-Path $package 'build\app.exe') @()
        $events = Require-Balanced
        if ($result.Status -ne 0 -or $result.Text -cne "42`nabc") {
            throw "Native string package failed: $($result.Text); $events"
        }
    } finally { Pop-Location }

    $cases = @(
        @{ Call = 's_text.copyUtf8Z()'; Error = 'expects one positional bound' },
        @{ Call = 's_text.copyUtf8Z(1, 2)'; Error = 'expects one positional bound' },
        @{ Call = 's_text.copyUtf8Z("bad")'; Error = 'expected int64' }
    )
    foreach ($case in $cases) {
        $bad = 'module app; import builtin.native as nt;' + $declarations +
               'void main() { unsafe { NativeResource s_text = new NativeResource(native_get(1), native_release); ' +
               $case.Call + '; } }'
        [IO.File]::WriteAllText($source, $bad)
        $result = Invoke-Captured $Compiler @('--emit-c', '--c-header', $header, $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Native string invalid call was not rejected ($($case.Error)): $($result.Text)"
        }
    }
    Write-Output 'PASS owned native strings, guarded bounds, UTF-8, and cleanup'
} finally {
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
