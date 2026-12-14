param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$ErrorActionPreference = 'Stop'
$examples = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'examples'
$dir = Join-Path ([IO.Path]::GetTempPath()) ('vo4-cli-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$generated = Join-Path $dir 'program.c'
New-Item -ItemType Directory -Path $app -Force | Out-Null
$previousFault = $env:VO4_FS_FAULT
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue

function Invoke-Program([string]$Path, [string]$Arguments, [string]$WorkingDirectory = '') {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $Path
    $start.Arguments = $Arguments
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.UTF8Encoding]::new($false)
    $start.StandardErrorEncoding = [Text.UTF8Encoding]::new($false)
    if ($WorkingDirectory) { $start.WorkingDirectory = $WorkingDirectory }
    $child = [Diagnostics.Process]::Start($start)
    $stdout = $child.StandardOutput.ReadToEndAsync()
    $stderr = $child.StandardError.ReadToEndAsync()
    $child.WaitForExit()
    $result = @{ Status = $child.ExitCode; Output = $stdout.Result; Error = $stderr.Result }
    $child.Dispose()
    return $result
}

try {
    $fixture = @'
module app;
import builtin.console as console;
import builtin.process as process;
import builtin.process { setExitCode };
alias ExitSetter = void Function(int64);
exception Problem { }
void main() {
    string v_mode = process.argumentAt(1) ?? "";
    NativeBuffer s_buffer = new NativeBuffer(3);
    string v_owned = `owned:${v_mode}`;
    ExitSetter v_set = setExitCode;
    if (v_mode == "finally") {
        try {
            process.setExitCode(4);
            return;
        } finally {
            process.setExitCode(9);
            console.writeError("finally");
        }
    }
    if (v_mode == "invalid" || v_mode == "overflow") {
        process.setExitCode(6);
        try {
            if (v_mode == "invalid") {
                v_set(-1);
            } else {
                process.setExitCode(4294967296);
            }
            throw Problem();
        } catch (process.ProcessError v_error) {
            console.writeError(`${v_error.v_operation}:${v_error.v_code}`);
        }
        return;
    }
    if (v_mode == "fatal") {
        process.setExitCode(0);
        throw Problem();
    }
    v_set(v_mode.tryParseInt64() ?? 0);
    console.write("stdout");
    console.writeError("stderr");
}
'@
    [IO.File]::WriteAllText($source, $fixture, [Text.UTF8Encoding]::new($false))
    $output = & $Compiler '--emit-c' $source $generated 2>&1
    if ($LASTEXITCODE) { throw "CLI fixture compilation failed: $($output -join "`n")" }
    $program = Join-Path $dir 'program.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-o' $program $generated
    if ($LASTEXITCODE) { throw 'CLI fixture build failed' }

    foreach ($case in @(
        @{ Arguments = ''; Status = 0 },
        @{ Arguments = '0 7'; Status = 7 },
        @{ Arguments = '0 2147483647'; Status = 2147483647 },
        @{ Arguments = '0 2147483648'; Status = -2147483648 },
        @{ Arguments = '0 4294967295'; Status = -1 }
    )) {
        $result = Invoke-Program $program $case.Arguments
        if ($result.Status -ne $case.Status -or $result.Output -cne 'stdout' -or $result.Error -cne 'stderr') {
            throw "Exit status case '$($case.Arguments)' failed: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    foreach ($mode in 'invalid', 'overflow') {
        $result = Invoke-Program $program "0 $mode"
        if ($result.Status -ne 6 -or $result.Output -cne '' -or $result.Error -cne 'exitCode:0') {
            throw "Invalid exit status '$mode' was not rejected: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    $result = Invoke-Program $program '0 finally'
    if ($result.Status -ne 9 -or $result.Output -cne '' -or $result.Error -cne 'finally') {
        throw "Exit status did not respect finally: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $program '0 fatal'
    if ($result.Status -ne 1 -or !$result.Error.Contains('Problem')) {
        throw "Unhandled exception did not override the chosen status: $($result.Status) $($result.Error)"
    }

    $probe = Join-Path $dir 'allocation.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $probe (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'CLI allocation probe build failed' }
    foreach ($mode in '7', 'invalid', 'finally') {
        $expectedStatus = if ($mode -eq '7') { 7 } elseif ($mode -eq 'invalid') { 6 } else { 9 }
        $expectedOutput = if ($mode -eq '7') { 'stdout' } else { '' }
        $expectedError = if ($mode -eq '7') { 'stderr' } elseif ($mode -eq 'invalid') { 'exitCode:0' } else { 'finally' }
        for ($failure = 1; $failure -le 32; $failure++) {
            $result = Invoke-Program $probe "$failure $mode"
            if ($result.Status -eq $expectedStatus -and $result.Output -ceq $expectedOutput -and $result.Error -ceq $expectedError) { break }
            if ($result.Status -ne 1 -or
                $result.Error -notmatch 'VO4 (string allocation|object allocation|native buffer allocation|exception storage) failed' -or
                $result.Error -match 'live allocation at exit|allocation accounting mismatch') {
                throw "CLI allocation failure $failure ($mode) was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
            }
        }
        if ($failure -eq 1 -or $failure -gt 32) { throw "CLI allocation failure sweep failed ($mode)" }
    }

    $example = Join-Path $examples '80_cli_status\app\main.vo4'
    [IO.File]::WriteAllText($source, [IO.File]::ReadAllText($example, [Text.UTF8Encoding]::new($false)),
                          [Text.UTF8Encoding]::new($false))
    $output = & $Compiler $source 2>&1
    if ($LASTEXITCODE) { throw "CLI example build failed: $($output -join "`n")" }
    $exampleExe = Join-Path $app 'main.exe'
    $result = Invoke-Program $exampleExe ''
    if ($result.Status -ne 2 -or $result.Output -cne '' -or $result.Error -cne "Usage: main <name>`r`n") {
        throw "CLI usage example failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $exampleExe 'Ada'
    if ($result.Status -ne 0 -or $result.Output -cne "Hello, Ada!`r`n" -or $result.Error -cne '') {
        throw "CLI success example failed: $($result.Status) $($result.Output) $($result.Error)"
    }

    $example = Join-Path $examples '88_text_copy\app\main.vo4'
    Copy-Item -LiteralPath $example -Destination $source -Force
    $output = & $Compiler $source 2>&1
    if ($LASTEXITCODE) { throw "Text copy example build failed: $($output -join "`n")" }
    $result = Invoke-Program $exampleExe '' $dir
    if ($result.Status -ne 2 -or $result.Output -cne '' -or $result.Error -cne "Usage: main <source> <destination>`r`n") {
        throw "Text copy usage failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $exampleExe 'one two three' $dir
    if ($result.Status -ne 2 -or $result.Output -cne '' -or $result.Error -cne "Usage: main <source> <destination>`r`n") {
        throw "Text copy extra-argument handling failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $input = Join-Path $dir 'input text.txt'
    $destination = Join-Path $dir 'output text.txt'
    $contents = [byte[]]@(0xef, 0xbb, 0xbf, 0x41, 0, 0xc3, 0xa9, 0x0d, 0x0a)
    $expectedBytes = [Convert]::ToBase64String($contents)
    [IO.File]::WriteAllBytes($input, $contents)
    [IO.File]::WriteAllText($destination, 'old')
    $result = Invoke-Program $exampleExe '"input text.txt" "output text.txt"' $dir
    if ($result.Status -ne 0 -or $result.Output -cne "Text copied.`r`n" -or $result.Error -cne '' -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($destination)) -cne $expectedBytes) {
        throw "Text copy replacement failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    $result = Invoke-Program $exampleExe '"input text.txt" "input text.txt"' $dir
    if ($result.Status -ne 0 -or $result.Output -cne "Text copied.`r`n" -or $result.Error -cne '' -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($input)) -cne $expectedBytes) {
        throw "Text copy to the same path failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    [IO.File]::WriteAllBytes($input, [byte[]]@())
    $result = Invoke-Program $exampleExe '"input text.txt" "new file.txt"' $dir
    if ($result.Status -ne 0 -or $result.Output -cne "Text copied.`r`n" -or $result.Error -cne '' -or
        (Get-Item -LiteralPath (Join-Path $dir 'new file.txt')).Length -ne 0) {
        throw "Empty text copy failed: $($result.Status) $($result.Output) $($result.Error)"
    }
    [IO.File]::WriteAllBytes($input, [byte[]]@(0xff))
    foreach ($case in @(
        @{ Arguments = '"input text.txt" "output text.txt"'; Operation = 'encoding' },
        @{ Arguments = '"missing.txt" "output text.txt"'; Operation = 'open' },
        @{ Arguments = '"output text.txt" "app"'; Operation = 'rename' }
    )) {
        $result = Invoke-Program $exampleExe $case.Arguments $dir
        if ($result.Status -ne 1 -or $result.Output -cne '' -or
            $result.Error -notmatch ("^File error: " + $case.Operation + " \(code \d+\)\r?\n$") -or
            [Convert]::ToBase64String([IO.File]::ReadAllBytes($destination)) -cne $expectedBytes) {
            throw "Text copy failure case failed: $($result.Status) $($result.Output) $($result.Error)"
        }
    }
    $result = Invoke-Program $exampleExe ('"output text.txt" "' + [char]0xd800 + '"') $dir
    if ($result.Status -ne 1 -or $result.Output -cne '' -or
        $result.Error -cne "Process error: encoding (code 1113)`r`n" -or
        [Convert]::ToBase64String([IO.File]::ReadAllBytes($destination)) -cne $expectedBytes) {
        throw "Text copy argument encoding failure was not reported: $($result.Status) $($result.Output) $($result.Error)"
    }

    $output = & $Compiler '--emit-c' $source $generated 2>&1
    if ($LASTEXITCODE) { throw "Text copy example emission failed: $($output -join "`n")" }
    $copyProbe = Join-Path $dir 'copy-probe.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $copyProbe (Join-Path $PSScriptRoot 'filesystem_probe.c')
    if ($LASTEXITCODE) { throw 'Text copy cleanup probe build failed' }
    for ($failure = 1; $failure -le 128; $failure++) {
        $probeInput = "$failure-source.txt"
        [IO.File]::WriteAllBytes((Join-Path $dir $probeInput), $contents)
        [IO.File]::WriteAllText($destination, 'old')
        $result = Invoke-Program $copyProbe "`"$probeInput`" `"output text.txt`"" $dir
        if ($result.Status -eq 0 -and $result.Output -ceq "Text copied.`r`n" -and $result.Error -ceq '') {
            if ([Convert]::ToBase64String([IO.File]::ReadAllBytes($destination)) -cne $expectedBytes) {
                throw 'Text copy probe produced incorrect contents'
            }
            break
        }
        if ($result.Status -ne 1 -or
            $result.Error -notmatch 'VO4 (string allocation|object allocation|exception storage) failed' -or
            $result.Error -match 'live allocation at exit|allocation accounting mismatch|filesystem handle leaked' -or
            [IO.File]::ReadAllText($destination) -cne 'old') {
            throw "Text copy allocation failure $failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
        if (Get-ChildItem -LiteralPath $dir -Filter '.vo4save-*.tmp') {
            throw "Text copy allocation failure $failure left a temporary file"
        }
    }
    if ($failure -eq 1 -or $failure -gt 128) { throw 'Text copy allocation failure sweep failed' }
    try {
        $env:VO4_FS_FAULT = 'save-rename'
        [IO.File]::WriteAllBytes((Join-Path $dir '0-source.txt'), $contents)
        [IO.File]::WriteAllText($destination, 'old')
        $result = Invoke-Program $copyProbe '"0-source.txt" "output text.txt"' $dir
        if ($result.Status -ne 1 -or $result.Output -cne '' -or
            $result.Error -notmatch '^File error: rename \(code \d+\)\r?\n$' -or
            [IO.File]::ReadAllText($destination) -cne 'old' -or
            (Get-ChildItem -LiteralPath $dir -Filter '.vo4save-*.tmp')) {
            throw "Text copy rename failure was not cleaned up: $($result.Status) $($result.Output) $($result.Error)"
        }
        $env:VO4_FS_FAULT = 'close'
        $result = Invoke-Program $copyProbe '"0-source.txt" "output text.txt"' $dir
        if ($result.Status -ne 1 -or $result.Output -cne '' -or
            $result.Error -notmatch '^File error: close \(code \d+\)\r?\nClose error: code \d+\r?\n$' -or
            [IO.File]::ReadAllText($destination) -cne 'old') {
            throw "Text copy close failure was not reported: $($result.Status) $($result.Output) $($result.Error)"
        }
    } finally { Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue }
    Write-Output "PASS text copy CLI and cleanup ($($failure - 1) allocation failures)"
    Write-Output 'PASS CLI stderr, exit statuses, exceptions, finally, example, and allocation failures'
} finally {
    $env:VO4_FS_FAULT = $previousFault
    Remove-Item -LiteralPath $dir -Recurse -Force
}
