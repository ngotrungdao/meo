param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$ErrorActionPreference = 'Stop'
$examples = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'examples'
$dir = Join-Path ([IO.Path]::GetTempPath()) ('vo4-process-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$generated = Join-Path $dir 'program.c'
New-Item -ItemType Directory -Path $app -Force | Out-Null

function Invoke-Program([string]$Path, [string]$Arguments) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $Path
    $start.Arguments = $Arguments
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.UTF8Encoding]::new($false)
    $start.StandardErrorEncoding = [Text.UTF8Encoding]::new($false)
    $process = [Diagnostics.Process]::Start($start)
    $output = $process.StandardOutput.ReadToEndAsync()
    $errorOutput = $process.StandardError.ReadToEndAsync()
    $process.WaitForExit()
    $result = @{ Status = $process.ExitCode; Output = $output.Result; Error = $errorOutput.Result }
    $process.Dispose()
    return $result
}

function Build-Source([string]$Text) {
    [IO.File]::WriteAllText($source, $Text, [Text.UTF8Encoding]::new($false))
    $output = & $Compiler '--emit-c' $source $generated 2>&1
    if ($LASTEXITCODE) { throw "Process test compilation failed: $($output -join "`n")" }
}

try {
    $fixture = @'
module app;
import builtin.process as process;
import builtin.process { argumentCount };
import builtin.console as console;
alias GetCount = int64 Function();
void main() {
    try {
        console.write("");
        GetCount v_count = argumentCount;
        int64 v_length = v_count() ?? -1;
        print(`count:${v_length}`);
        print(process.argumentAt(-1) == null);
        print(process.argumentAt(v_length) == null);
        print(process.argumentAt(9223372036854775807) == null);
        int64 v_index = 0;
        while (v_index < v_length) {
            string? v_text = process.argumentAt(v_index);
            print(`arg:${v_text}`);
            v_index = v_index + 1;
        }
    } catch (process.ProcessError v_error) {
        print(`error:${v_error.v_operation}:${v_error.v_code}`);
    }
}
'@
    Build-Source $fixture
    $program = Join-Path $dir 'program.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-o' $program $generated
    if ($LASTEXITCODE) { throw 'Process test executable build failed' }

    $result = Invoke-Program $program ''
    if ($result.Status -ne 0 -or $result.Output -cne "count:0`r`ntrue`r`ntrue`r`ntrue`r`n" -or $result.Error) {
        throw "Empty argument case failed: $($result.Output) $($result.Error)"
    }
    $unicode = ([string][char]0x00e9) + [char]::ConvertFromUtf32(0x1f642)
    $arguments = '"alpha" "" "two words" "' + $unicode + '" "tail\\\"quote"'
    $expected = "count:5`r`ntrue`r`ntrue`r`ntrue`r`narg:alpha`r`narg:`r`narg:two words`r`narg:$unicode`r`narg:tail\`"quote`r`n"
    $result = Invoke-Program $program $arguments
    if ($result.Status -ne 0 -or $result.Output -cne $expected -or $result.Error) {
        throw "Argument case failed: $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $program ('"first" "' + [char]0xd800 + '"')
    if ($result.Status -ne 0 -or $result.Output -cne "count:2`r`ntrue`r`ntrue`r`ntrue`r`narg:first`r`nerror:encoding:1113`r`n" -or $result.Error) {
        throw "Invalid UTF-16 case failed: $($result.Output) $($result.Error)"
    }
    $errorProbe = Join-Path $dir 'error-probe.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $errorProbe (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'Process error cleanup probe build failed' }
    $result = Invoke-Program $errorProbe ('0 "first" "' + [char]0xd800 + '"')
    if ($result.Status -ne 0 -or
        $result.Output -cne "count:3`r`ntrue`r`ntrue`r`ntrue`r`narg:0`r`narg:first`r`nerror:encoding:1113`r`n" -or $result.Error) {
        throw "Process error cleanup failed: $($result.Output) $($result.Error)"
    }
    foreach ($failureMode in 1, 2) {
        $failureProbe = Join-Path $dir "system-error-$failureMode.exe"
        & $Tcc '-std=c99' "-DPROCESS_FAILURE=$failureMode" '-I' $dir '-o' $failureProbe `
            (Join-Path $PSScriptRoot 'process_error_probe.c')
        if ($LASTEXITCODE) { throw "Process system error probe $failureMode build failed" }
        $result = Invoke-Program $failureProbe ''
        if ($result.Status -ne 0 -or $result.Output -cne "error:arguments:5`r`n" -or $result.Error) {
            throw "Process system error $failureMode was not reported: $($result.Output) $($result.Error)"
        }
    }

    [IO.File]::WriteAllText($source, @'
module app;
import builtin.process as process;
void main() { print(process.argumentAt("wrong")); }
'@, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Program $Compiler ('--emit-c "' + $source + '" "' + $generated + '"')
    if ($result.Status -eq 0 -or !$result.Error.Contains('expected int64')) {
        throw "Process argument type was not rejected: $($result.Output) $($result.Error)"
    }

    $example = Join-Path $examples '79_process_arguments\app\main.vo4'
    [IO.File]::WriteAllText($source, [IO.File]::ReadAllText($example, [Text.UTF8Encoding]::new($false)),
                          [Text.UTF8Encoding]::new($false))
    $output = & $Compiler $source 2>&1
    if ($LASTEXITCODE) { throw "Process example build failed: $($output -join "`n")" }
    $exampleExe = Join-Path $app 'main.exe'
    $result = Invoke-Program $exampleExe ''
    if ($result.Status -ne 0 -or $result.Output -cne "No arguments.`r`n" -or $result.Error) {
        throw "Process example without arguments failed: $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $exampleExe '"hello" "two words"'
    if ($result.Status -ne 0 -or $result.Output -cne "Argument 0: hello`r`nArgument 1: two words`r`n" -or $result.Error) {
        throw "Process example with arguments failed: $($result.Output) $($result.Error)"
    }

    $header = Join-Path $dir 'api.h'
    $provider = Join-Path $dir 'api.c'
    $object = Join-Path $dir 'api.o'
    $archive = Join-Path $dir 'api.a'
    [IO.File]::WriteAllText($header, "#include <stdint.h>`nint64_t answer(void);`n")
    [IO.File]::WriteAllText($provider, "#include <stdint.h>`nint64_t answer(void) { return 42; }`n")
    & $Tcc '-std=c99' '-c' '-o' $object $provider
    if ($LASTEXITCODE) { throw 'Process native provider build failed' }
    & $Tcc '-ar' 'rcs' $archive $object
    if ($LASTEXITCODE) { throw 'Process native provider archive failed' }
    $nativeApp = Join-Path $dir 'native\app'
    New-Item -ItemType Directory -Path $nativeApp -Force | Out-Null
    $nativeSource = Join-Path $nativeApp 'main.vo4'
    [IO.File]::WriteAllText($nativeSource, @'
module app;
import builtin.process as process;
extern "C" int64 answer();
void main() {
    print(process.argumentCount());
    unsafe { print(answer()); }
}
'@, [Text.UTF8Encoding]::new($false))
    $output = & $Compiler '--c-header' $header '--native-lib' $archive $nativeSource 2>&1
    if ($LASTEXITCODE) { throw "Process native build failed: $($output -join "`n")" }
    $result = Invoke-Program (Join-Path $nativeApp 'main.exe') 'hello'
    if ($result.Status -ne 0 -or $result.Output -cne "1`r`n42`r`n" -or $result.Error) {
        throw "Process native executable failed: $($result.Output) $($result.Error)"
    }

    Build-Source @'
module app;
import builtin.process as process;
void main() {
    string v_first = process.argumentAt(1) ?? "";
    string v_second = process.argumentAt(1) ?? "";
    print(v_first == v_second);
}
'@
    $probe = Join-Path $dir 'allocation.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $probe (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'Process allocation probe build failed' }
    for ($failure = 1; $failure -le 32; $failure++) {
        $result = Invoke-Program $probe "$failure payload"
        if ($result.Status -eq 0 -and $result.Output -ceq "true`r`n" -and !$result.Error) { break }
        if ($result.Status -ne 1 -or !$result.Error.Contains('VO4 string allocation failed') -or
            $result.Error -match 'live allocation at exit|allocation accounting mismatch') {
            throw "Process allocation failure $failure was not cleaned up: $($result.Output) $($result.Error)"
        }
    }
    if ($failure -eq 1 -or $failure -gt 32) { throw 'Process allocation failure sweep did not complete as expected' }
    $argumentFailures = $failure - 1

    $commandProbe = Join-Path $dir 'command-line-probe.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $commandProbe (Join-Path $PSScriptRoot 'process_commandline_probe.c')
    if ($LASTEXITCODE) { throw 'Process command-line probe build failed' }
    $result = Invoke-Program $commandProbe ''
    if ($result.Status -ne 0 -or $result.Output -cne "PASS Windows child argument quoting and cleanup`r`n" -or $result.Error) {
        throw "Process command-line probe failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $commandProbe 'allocation'
    if ($result.Status -ne 1 -or !$result.Error.Contains('VO4 string allocation failed') -or
        $result.Error.Contains('command line allocation leaked')) {
        throw "Process command-line allocation failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
    }
    $childProbe = Join-Path $dir 'child-probe.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $childProbe (Join-Path $PSScriptRoot 'process_child_probe.c')
    if ($LASTEXITCODE) { throw 'Owned child probe build failed' }
    for ($failure = 0; $failure -le 48; $failure++) {
        $result = Invoke-Program $childProbe "$failure"
        if ($result.Status -eq 0 -and $result.Output -ceq "PASS owned child startup and cleanup`r`n" -and !$result.Error) {
            if ($failure -gt 0) { break }
            continue
        }
        if ($failure -eq 0 -or $result.Status -ne 1 -or
            $result.Error -notmatch 'VO4 (object|string) allocation failed' -or
            $result.Error -match 'child (allocation|handle) leaked|untracked or double free') {
            throw "Owned child failure $failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    if ($failure -le 1 -or $failure -gt 48) { throw 'Owned child allocation sweep failed' }
    Write-Output "PASS owned child lifecycle ($($failure - 1) allocation failures)"
    $unicodeDir = Join-Path $dir ("lookup space " + [char]0x00e9)
    New-Item -ItemType Directory -Path $unicodeDir | Out-Null
    $unicodeChildProbe = Join-Path $unicodeDir 'child-probe.exe'
    Copy-Item -LiteralPath $childProbe -Destination $unicodeChildProbe
    $result = Invoke-Program $unicodeChildProbe '0'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS owned child startup and cleanup`r`n" -or $result.Error) {
        throw "Unicode PATH lookup failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    foreach ($fault in 1..5) {
        $result = Invoke-Program $childProbe "lookup-fault-$fault"
        if ($result.Status -ne 0 -or $result.Output -cne "PASS child lookup failure cleanup`r`n" -or $result.Error) {
            throw "PATH lookup failure $fault was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    foreach ($case in @(
        @{ Mode = 'terminate-failure'; Error = "VO4 child cleanup: termination failed (code 5)`r`n" },
        @{ Mode = 'terminate-other-failure'; Error = "VO4 child cleanup: termination failed (code 6)`r`n" },
        @{ Mode = 'close-failure'; Error = "VO4 child cleanup: thread close failed (code 6)`r`n" }
    )) {
        $result = Invoke-Program $childProbe $case.Mode
        if ($result.Status -ne 0 -or $result.Output -cne "PASS owned child cleanup failure reporting`r`n" -or
            $result.Error -cne $case.Error) {
            throw "Owned child $($case.Mode) was not reported and cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    Write-Output 'PASS owned child cleanup failure reporting'
    $result = Invoke-Program $childProbe 'exit-race'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS child exit race cleanup`r`n" -or $result.Error) {
        throw "Child exit race cleanup failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    Write-Output 'PASS child exit race cleanup'
    $result = Invoke-Program $childProbe 'exit-race-wait-failure'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS child exit race cleanup`r`n" -or
        $result.Error -cne ("VO4 child cleanup: exit confirmation wait failed (code 6)`r`n" +
                            "VO4 child cleanup: termination failed (code 5)`r`n")) {
        throw "Child exit confirmation failure was not reported: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $childProbe 'exit-race-stress'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS child exit race stress`r`n" -or $result.Error) {
        throw "Child exit race stress failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    Write-Output 'PASS child exit race stress and confirmation failure reporting'
    $pipeProbe = Join-Path $dir 'pipe-probe.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $pipeProbe (Join-Path $PSScriptRoot 'process_pipe_probe.c')
    if ($LASTEXITCODE) { throw 'Owned pipe probe build failed' }
    $result = Invoke-Program $pipeProbe 'stream'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS child streaming and cleanup`r`n" -or $result.Error) {
        throw "Child streaming probe failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    Write-Output 'PASS child streaming and cleanup'
    $result = Invoke-Program $pipeProbe '0'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS owned overlapped pipe pairs`r`n" -or $result.Error) {
        throw "Owned pipe probe failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $pipeProbe '1'
    if ($result.Status -ne 1 -or !$result.Error.Contains('VO4 object allocation failed') -or
        $result.Error -match 'pipe (allocation|handle|library) leaked') {
        throw "Pipe allocation failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
    }
    foreach ($fault in 2..12) {
        $result = Invoke-Program $pipeProbe "$fault"
        if ($result.Status -ne 0 -or $result.Output -cne "PASS pipe failure cleanup`r`n" -or $result.Error) {
            throw "Pipe failure $fault was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    Write-Output 'PASS owned pipe creation and failure cleanup'
    $result = Invoke-Program $pipeProbe 'pipe-close-failure'
    if ($result.Status -ne 0 -or $result.Output -cne "PASS owned overlapped pipe pairs`r`n" -or
        $result.Error -cne "VO4 child cleanup: pipe close failed (code 6)`r`n") {
        throw "Pipe close failure was not reported: $($result.Status) $($result.Output) $($result.Error)"
    }
    foreach ($fault in 13..22) {
        $result = Invoke-Program $pipeProbe "$fault"
        if ($result.Status -ne 0 -or $result.Output -cne "PASS redirected child failure cleanup`r`n" -or $result.Error) {
            throw "Redirected child failure $fault was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    for ($failure = 1; $failure -le 32; $failure++) {
        $result = Invoke-Program $pipeProbe "alloc-$failure"
        if ($result.Status -eq 0 -and $result.Output -ceq "PASS owned overlapped pipe pairs`r`n" -and !$result.Error) { break }
        if ($result.Status -ne 1 -or $result.Error -notmatch 'VO4 (object|string) allocation failed' -or
            $result.Error -match 'pipe (allocation|handle|library|security descriptor) leaked') {
            throw "Redirected child allocation failure $failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    if ($failure -le 1 -or $failure -gt 32) { throw 'Redirected child allocation sweep failed' }
    Write-Output "PASS redirected child failure cleanup ($($failure - 1) allocation failures)"

    $streamExample = Join-Path $examples '89_process_streams\app\main.vo4'
    [IO.File]::WriteAllText($source, [IO.File]::ReadAllText($streamExample, [Text.UTF8Encoding]::new($false)),
                          [Text.UTF8Encoding]::new($false))
    $output = & $Compiler $source 2>&1
    if ($LASTEXITCODE) { throw "Streaming example build failed: $($output -join "`n")" }
    $exampleExe = Join-Path $app 'main.exe'
    $result = Invoke-Program $exampleExe ('"' + $pipeProbe + '" stream-emit')
    $actual = @($result.Output.TrimEnd("`r", "`n") -split "`r`n" | Sort-Object)
    $expected = @('stdout byte: 65', 'stdout byte: 0', 'stdout byte: 255', 'stderr byte: 33', 'exit: 7' | Sort-Object)
    if ($result.Status -ne 0 -or ($actual -join "`n") -cne ($expected -join "`n") -or $result.Error) {
        throw "Streaming example failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $utf8Example = Join-Path $examples '90_process_utf8\app\main.vo4'
    $utf8App = Join-Path $dir 'utf8\app'
    New-Item -ItemType Directory -Path $utf8App -Force | Out-Null
    $utf8Source = Join-Path $utf8App 'main.vo4'
    [IO.File]::WriteAllText($utf8Source, [IO.File]::ReadAllText($utf8Example, [Text.UTF8Encoding]::new($false)),
                          [Text.UTF8Encoding]::new($false))
    $output = & $Compiler $utf8Source 2>&1
    if ($LASTEXITCODE) { throw "UTF-8 streaming example build failed: $($output -join "`n")" }
    $utf8Exe = Join-Path $utf8App 'main.exe'
    $result = Invoke-Program $utf8Exe ('"' + $pipeProbe + '" stream-text')
    $expectedStdout = [string][char]0x20ac
    $expectedStderr = [char]::ConvertFromUtf32(0x1f642) + "`r`nexit: 0`r`n"
    if ($result.Status -ne 0 -or $result.Output -cne $expectedStdout -or $result.Error -cne $expectedStderr) {
        throw "UTF-8 streaming example failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    foreach ($case in @(@('stream-invalid-text', 2), @('stream-truncated-text', 0))) {
        $result = Invoke-Program $utf8Exe ('"' + $pipeProbe + '" ' + $case[0])
        if ($result.Status -ne 1 -or $result.Output -or $result.Error -cne "UTF-8 error: utf8:$($case[1])`r`n") {
            throw "UTF-8 streaming error $($case[0]) failed: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    $previousPath = $env:PATH
    try {
        $env:PATH = $dir
        $result = Invoke-Program $exampleExe 'pipe-probe stream-emit'
    } finally {
        $env:PATH = $previousPath
    }
    $actual = @($result.Output.TrimEnd("`r", "`n") -split "`r`n" | Sort-Object)
    if ($result.Status -ne 0 -or ($actual -join "`n") -cne ($expected -join "`n") -or $result.Error) {
        throw "Streaming example PATH lookup failed: $($result.Status) $($result.Output) $($result.Error)"
    }

    $streamFixture = Join-Path $PSScriptRoot 'process_streams.vo4'
    Build-Source ([IO.File]::ReadAllText($streamFixture, [Text.UTF8Encoding]::new($false)))
    $streamProbe = Join-Path $dir 'stream-probe.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $streamProbe (Join-Path $PSScriptRoot 'process_pipe_probe.c')
    if ($LASTEXITCODE) { throw 'Public streaming cleanup probe build failed' }
    $expected = ("true`r`n" * 9)
    for ($failure = 0; $failure -le 96; $failure++) {
        $result = Invoke-Program $streamProbe ("run-generated-$failure `"$pipeProbe`"")
        if ($result.Status -eq 0 -and $result.Output -ceq $expected -and !$result.Error) {
            if ($failure -gt 0) { break }
            continue
        }
        if ($failure -eq 0 -or $result.Status -ne 1 -or
            $result.Error -notmatch 'VO4 ((object|string|native buffer|embedded list|exception storage).*failed|weak handle acquisition failed)' -or
            $result.Error -match 'pipe (allocation|handle|library|security descriptor|arguments) leaked|untracked') {
            throw "Public streaming failure $failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    if ($failure -le 1 -or $failure -gt 96) { throw 'Public streaming allocation sweep failed' }
    Write-Output "PASS public streaming example and cleanup ($($failure - 1) allocation failures)"

    $rejections = @(
        @{ Code = 'void main() { process.ChildProcess w_child; }'; Error = 'only as a strong local' },
        @{ Code = 'class Holder { process.ChildProcess w_child; } void main() {}'; Error = 'only as a strong local' },
        @{ Code = 'class Holder { static process.ChildProcess s_child = new process.ChildProcess("", null); } void main() {}'; Error = 'only as a strong local' },
        @{ Code = 'void f(process.ChildProcess w_child) {} void main() {}'; Error = 'only as a strong local' },
        @{ Code = 'void main() { List<int64> s_args = new List<int64>(); process.ChildProcess s_child = new process.ChildProcess("x", s_args); }'; Error = 'requires a local List<string>' },
        @{ Code = 'void main() { List<string> s_args = new List<string>(); process.ChildProcess s_child = new process.ChildProcess("x", s_args); s_child.readStdout(null, 0, 1); }'; Error = 'requires a strong NativeBuffer local' },
        @{ Code = 'void main() { List<string> s_args = new List<string>(); process.ChildProcess s_child = new process.ChildProcess("x", s_args); s_child.wait(1, 0); }'; Error = 'expected' },
        @{ Code = 'void main() { List<string> s_args = new List<string>(); process.ChildProcess s_child = new process.ChildProcess("x", s_args); print(s_child[0]); }'; Error = 'does not support indexing' },
        @{ Code = 'alias Check = int64 Function(); void main() { List<string> s_args = new List<string>(); process.ChildProcess s_child = new process.ChildProcess("x", s_args); Check s_check = () { return s_child.exitCode() ?? 0; }; }'; Error = 'closure cannot capture strong owner' }
    )
    foreach ($case in $rejections) {
        [IO.File]::WriteAllText($source, "module app; import builtin.process as process; $($case.Code)", [Text.UTF8Encoding]::new($false))
        [IO.File]::WriteAllText($generated, 'preserved')
        $result = Invoke-Program $Compiler ('--emit-c "' + $source + '" "' + $generated + '"')
        if ($result.Status -eq 0 -or !$result.Error.Contains($case.Error) -or
            [IO.File]::ReadAllText($generated) -cne 'preserved') {
            throw "Expected streaming ownership/type rejection '$($case.Error)': $($result.Output) $($result.Error)"
        }
    }

    Build-Source @'
module app;
import builtin.process as process;
void main() {
    List<string> s_arguments = new List<string>();
    s_arguments.add("stream-hold");
    try {
        process.ChildProcess s_child = new process.ChildProcess(process.argumentAt(1) ?? "", s_arguments);
        s_child.wait(process.StreamReady.Stdout, 0);
        print("unexpected success");
    } catch (process.ProcessError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code > 0);
    }
}
'@
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $streamProbe (Join-Path $PSScriptRoot 'process_pipe_probe.c')
    if ($LASTEXITCODE) { throw 'Public streaming system failure probe build failed' }
    foreach ($fault in @(2..20) + @(23, 24, 25)) {
        $result = Invoke-Program $streamProbe ("run-generated-fault-$fault `"$pipeProbe`"")
        if ($result.Status -ne 0 -or $result.Output -notmatch '^[A-Za-z]+\r\ntrue\r\n$' -or $result.Error) {
            throw "Public streaming system failure $fault was not reported and cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
    }

    Build-Source @'
module app;
import builtin.process { ChildProcess, StreamReady, ProcessError };
void main() {
    List<string> s_arguments = new List<string>();
    try { ChildProcess s_child = new ChildProcess("", s_arguments); }
    catch (ProcessError v_error) { print(v_error.v_operation); }
}
'@
    Write-Output "PASS process arguments, Unicode, example, and $argumentFailures allocation failures"
} finally {
    Remove-Item -LiteralPath $dir -Recurse -Force
}
