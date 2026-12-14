param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$ErrorActionPreference = 'Stop'
$examples = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'examples'
$dir = Join-Path ([IO.Path]::GetTempPath()) ('vo4-console-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$generated = Join-Path $dir 'program.c'
$buildNumber = 0
$allocationProbe = Join-Path $dir 'allocation-probe.exe'
New-Item -ItemType Directory -Path $app -Force | Out-Null

function Invoke-WithInput([string]$Path, [byte[]]$InputBytes, [string[]]$Arguments = @()) {
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $Path
    $start.Arguments = [string]::Join(' ', $Arguments)
    $start.WorkingDirectory = $dir
    $start.UseShellExecute = $false
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.UTF8Encoding]::new($false)
    $start.StandardErrorEncoding = [Text.UTF8Encoding]::new($false)
    $process = [Diagnostics.Process]::new()
    $process.StartInfo = $start
    if (!$process.Start()) { throw "Could not start $Path" }
    $outputTask = $process.StandardOutput.ReadToEndAsync()
    $errorTask = $process.StandardError.ReadToEndAsync()
    $process.StandardInput.BaseStream.Write($InputBytes, 0, $InputBytes.Length)
    $process.StandardInput.Close()
    $process.WaitForExit()
    return @{ Status = $process.ExitCode; Output = $outputTask.Result; Error = $errorTask.Result }
}

function Build-Program([string]$Text) {
    $script:buildNumber++
    $script:program = Join-Path $dir ("program-$script:buildNumber.exe")
    $script:allocationProbe = Join-Path $dir ("allocation-probe-$script:buildNumber.exe")
    [IO.File]::WriteAllText($source, $Text, [Text.UTF8Encoding]::new($false))
    $compilerOutput = & $Compiler '--emit-c' $source $generated 2>&1
    if ($LASTEXITCODE) { throw "Console input compilation failed: $($compilerOutput -join "`n")" }
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-o' $program $generated
    if ($LASTEXITCODE) { throw 'Console input program build failed' }
}

try {
    $lines = @'
module app;
import builtin.console as console;
void emitLine(string? v_line) {
    if (v_line == null) {
        print("EOF|");
    } else {
        string v_text = v_line ?? "";
        print(`LINE:${v_text.byteLength()}:${v_text.codePointCount()}|`);
    }
}
void main() {
    emitLine(console.readLine());
    emitLine(console.readLine());
    emitLine(console.readLine());
    emitLine(console.readLine());
    emitLine(console.readLine());
}
'@
    Build-Program $lines
    $cases = @(
        @{
            Name = 'CRLF, blank, Unicode, and unterminated final line'
            Input = [byte[]]@(111, 110, 101, 13, 10, 13, 10, 104, 0xc3, 0xa9, 108, 108, 111)
            Expected = 'LINE:3:3|LINE:0:0|LINE:6:5|EOF|EOF|'
        },
        @{
            Name = 'immediate EOF'
            Input = [byte[]]@()
            Expected = 'EOF|EOF|EOF|EOF|EOF|'
        },
        @{
            Name = 'redirected Ctrl+Z is input, not EOF'
            Input = [byte[]]@(0x61, 0x1a, 0x62, 10)
            Expected = 'LINE:3:3|EOF|EOF|EOF|EOF|'
        }
    )
    foreach ($case in $cases) {
        $result = Invoke-WithInput $program $case.Input
        $expected = $case.Expected.Replace('|', "|`r`n")
        if ($result.Status -ne 0 -or $result.Output -cne $expected) {
            throw "Console input case '$($case.Name)' failed (status $($result.Status)): $($result.Output) $($result.Error)"
        }
    }

    $longLine = 'x' * 8192
    $result = Invoke-WithInput $program ([Text.Encoding]::UTF8.GetBytes($longLine))
    $expected = "LINE:8192:8192|EOF|EOF|EOF|EOF|".Replace('|', "|`r`n")
    if ($result.Status -ne 0 -or $result.Output -cne $expected) {
        throw "Long console line failed: $($result.Output) $($result.Error)"
    }

    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $allocationProbe `
        (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'Console allocation probe build failed' }
    $longInput = [Text.Encoding]::ASCII.GetBytes($longLine)
    for ($failure = 1; $failure -le 16; $failure++) {
        $result = Invoke-WithInput $allocationProbe $longInput @("$failure")
        if ($result.Status -eq 0 -and $result.Output -ceq $expected) { break }
        if ($result.Status -ne 1 -or
            !$result.Error.Contains('VO4 string allocation failed') -or
            $result.Error -match 'live allocation at exit|allocation accounting mismatch') {
            throw "Console allocation failure $failure was not cleaned up: $($result.Output) $($result.Error)"
        }
    }
    if ($failure -gt 16) { throw 'Console allocation failure sweep exceeded its limit' }

    $encodingError = @'
module app;
import builtin.console { readLine, ConsoleError };
void main() {
    try {
        string? v_line = readLine();
        print("unexpected success");
    } catch (ConsoleError v_error) {
        print(`ERROR:${v_error.v_operation}:${v_error.v_offset}|`);
    }
}
'@
    Build-Program $encodingError
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $allocationProbe `
        (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'Console encoding-error allocation probe build failed' }
    $result = Invoke-WithInput $allocationProbe ([byte[]]@(0x61, 0xff))
    if ($result.Status -ne 0 -or $result.Output -cne "ERROR:encoding:1|`r`n" -or
        $result.Error -match 'live allocation at exit|allocation accounting mismatch') {
        throw "Invalid UTF-8 was not reported with its byte offset: $($result.Output) $($result.Error)"
    }

    $prompt = @'
module app;
import builtin.console { write, readLine };
void main() {
    write("Your name: ");
    string? v_name = readLine();
    write(`Hello, ${v_name ?? "EOF"}!`);
}
'@
    Build-Program $prompt
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $program
    $start.UseShellExecute = $false
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.UTF8Encoding]::new($false)
    $child = [Diagnostics.Process]::Start($start)
    try {
        $buffer = [char[]]::new(11)
        $read = $child.StandardOutput.ReadBlockAsync($buffer, 0, $buffer.Length)
        if (!$read.Wait(5000) -or $read.Result -ne $buffer.Length -or
            [string]::new($buffer) -cne 'Your name: ') {
            throw 'Console prompt was not flushed before waiting for input'
        }
        $name = 'H' + [char]0xE9 + ' ' + [char]::ConvertFromUtf32(0x1F600)
        $inputBytes = [Text.Encoding]::UTF8.GetBytes($name + "`n")
        $child.StandardInput.BaseStream.Write($inputBytes, 0, $inputBytes.Length)
        $child.StandardInput.Close()
        $remaining = $child.StandardOutput.ReadToEndAsync()
        $errors = $child.StandardError.ReadToEndAsync()
        if (!$child.WaitForExit(5000)) { throw 'Console prompt program did not exit' }
        if ($child.ExitCode -ne 0 -or $remaining.Result -cne "Hello, $name!") {
            throw "Console prompt output failed: $($remaining.Result) $($errors.Result)"
        }
    } finally {
        if (!$child.HasExited) { $child.Kill(); $child.WaitForExit() }
        $child.Dispose()
    }

    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $allocationProbe `
        (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'Console prompt allocation probe build failed' }
    $name = 'a' * 64
    for ($failure = 1; $failure -le 16; $failure++) {
        $result = Invoke-WithInput $allocationProbe ([Text.Encoding]::ASCII.GetBytes("$name`n")) @("$failure")
        if ($result.Status -eq 0 -and $result.Output -ceq "Your name: Hello, $name!") { break }
        if ($result.Status -ne 1 -or
            !$result.Error.Contains('VO4 string allocation failed') -or
            $result.Error -match 'live allocation at exit|allocation accounting mismatch') {
            throw "Console prompt allocation failure $failure was not cleaned up: $($result.Output) $($result.Error)"
        }
    }
    if ($failure -gt 16) { throw 'Console prompt allocation failure sweep exceeded its limit' }

    $errorPrompt = @'
module app;
import builtin.console { writeError, readLine };
alias ErrorWriter = void Function(string);
void main() {
    ErrorWriter v_write = writeError;
    v_write("Error prompt: ");
    string? v_text = readLine();
    writeError(`Error: ${v_text ?? "EOF"}`);
    print("stdout");
}
'@
    Build-Program $errorPrompt
    $start = [Diagnostics.ProcessStartInfo]::new()
    $start.FileName = $program
    $start.UseShellExecute = $false
    $start.RedirectStandardInput = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardErrorEncoding = [Text.UTF8Encoding]::new($false)
    $child = [Diagnostics.Process]::Start($start)
    try {
        $buffer = [char[]]::new(14)
        $read = $child.StandardError.ReadBlockAsync($buffer, 0, $buffer.Length)
        if (!$read.Wait(5000) -or $read.Result -ne $buffer.Length -or
            [string]::new($buffer) -cne 'Error prompt: ') {
            throw 'Console error output was not flushed before waiting for input'
        }
        $name = 'H' + [char]0xE9 + ' ' + [char]::ConvertFromUtf32(0x1F600)
        $inputBytes = [Text.Encoding]::UTF8.GetBytes($name + "`n")
        $child.StandardInput.BaseStream.Write($inputBytes, 0, $inputBytes.Length)
        $child.StandardInput.Close()
        $stdout = $child.StandardOutput.ReadToEndAsync()
        $stderr = $child.StandardError.ReadToEndAsync()
        if (!$child.WaitForExit(5000)) { throw 'Console error output program did not exit' }
        if ($child.ExitCode -ne 0 -or $stdout.Result -cne "stdout`r`n" -or $stderr.Result -cne "Error: $name") {
            throw "Console error stream failed: $($stdout.Result) $($stderr.Result)"
        }
    } finally {
        if (!$child.HasExited) { $child.Kill(); $child.WaitForExit() }
        $child.Dispose()
    }

    $echo = @'
module app;
import builtin.console as console;
void main() {
    string v_line = console.readLine() ?? "";
    console.write(v_line);
}
'@
    Build-Program $echo
    $result = Invoke-WithInput $program ([byte[]]@(0x61, 0x00, 0x62, 10))
    if ($result.Status -ne 0 -or $result.Output -cne ("a" + [char]0 + "b")) {
        throw "Console write did not preserve an embedded NUL: $($result.Error)"
    }

    $parseInput = @'
module app;
import builtin.console as console;
void main() {
    string v_line = console.readLine() ?? "";
    print(v_line.tryParseInt64() ?? -1);
}
'@
    Build-Program $parseInput
    $parseCases = @(
        @{ Input = [byte[]]@(0x31, 0x00, 0x32, 10); Expected = '-1' },
        @{ Input = [Text.Encoding]::ASCII.GetBytes("-42`n"); Expected = '-42' },
        @{ Input = [Text.Encoding]::ASCII.GetBytes("9223372036854775808`n"); Expected = '-1' }
    )
    foreach ($case in $parseCases) {
        $result = Invoke-WithInput $program $case.Input
        if ($result.Status -ne 0 -or $result.Output -cne ($case.Expected + "`r`n")) {
            throw "Console integer parsing failed: $($result.Output) $($result.Error)"
        }
    }

    $exampleSource = Join-Path $examples '78_console_input\app\main.vo4'
    Build-Program ([IO.File]::ReadAllText($exampleSource, [Text.UTF8Encoding]::new($false)))
    $exampleCases = @(
        @{ Input = [Text.Encoding]::UTF8.GetBytes("  +42  `n"); Expected = "Enter an integer: You entered: 42`r`n" },
        @{ Input = [Text.Encoding]::UTF8.GetBytes("invalid`n9223372036854775808`n-8`n"); Expected = "Enter an integer: Please enter a valid int64.`r`nEnter an integer: Please enter a valid int64.`r`nEnter an integer: You entered: -8`r`n" },
        @{ Input = [byte[]]@(); Expected = "Enter an integer: End of input.`r`n" },
        @{ Input = [Text.Encoding]::UTF8.GetBytes("`n"); Expected = "Enter an integer: Please enter a valid int64.`r`nEnter an integer: End of input.`r`n" },
        @{ Input = [byte[]]@(0xff, 10); Expected = "Enter an integer: Console error: encoding (code 0)`r`n" }
    )
    foreach ($case in $exampleCases) {
        $result = Invoke-WithInput $program $case.Input
        if ($result.Status -ne 0 -or $result.Output -cne $case.Expected) {
            throw "Console example failed: $($result.Output) $($result.Error)"
        }
    }
    $compilerOutput = & $Compiler $source 2>&1
    if ($LASTEXITCODE) { throw "Console example direct build failed: $($compilerOutput -join "`n")" }
    foreach ($case in $exampleCases) {
        $result = Invoke-WithInput (Join-Path $app 'main.exe') $case.Input
        if ($result.Status -ne 0 -or $result.Output -cne $case.Expected) {
            throw "Directly compiled console example failed: $($result.Output) $($result.Error)"
        }
    }
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $allocationProbe `
        (Join-Path $PSScriptRoot 'allocation_probe.c')
    if ($LASTEXITCODE) { throw 'Console example allocation probe build failed' }
    $exampleInput = [Text.Encoding]::UTF8.GetBytes("invalid`n 42 `n")
    $expectedExample = "Enter an integer: Please enter a valid int64.`r`nEnter an integer: You entered: 42`r`n"
    for ($failure = 1; $failure -le 32; $failure++) {
        $result = Invoke-WithInput $allocationProbe $exampleInput @("$failure")
        if ($result.Status -eq 0 -and $result.Output -ceq $expectedExample) { break }
        if ($result.Status -ne 1 -or
            !$result.Error.Contains('VO4 string allocation failed') -or
            $result.Error -match 'live allocation at exit|allocation accounting mismatch') {
            throw "Console example allocation failure $failure was not cleaned up: $($result.Output) $($result.Error)"
        }
    }
    if ($failure -eq 1 -or $failure -gt 32) { throw 'Console example allocation failure sweep did not complete as expected' }

    $writeFailure = @'
module app;
import builtin.console as console;
exception UnexpectedSuccess { }
void main() {
    try {
        console.write("prompt");
        throw UnexpectedSuccess();
    } catch (console.ConsoleError v_error) {
        if (v_error.v_operation != "write" || v_error.v_code == 0 || v_error.v_offset != -1) {
            throw UnexpectedSuccess();
        }
    }
    try {
        console.writeError("error");
        throw UnexpectedSuccess();
    } catch (console.ConsoleError v_error2) {
        if (v_error2.v_operation != "writeError" || v_error2.v_code == 0 || v_error2.v_offset != -1) {
            throw UnexpectedSuccess();
        }
    }
}
'@
    Build-Program $writeFailure
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $allocationProbe `
        (Join-Path $PSScriptRoot 'console_write_probe.c')
    if ($LASTEXITCODE) { throw 'Console write error probe build failed' }
    $result = Invoke-WithInput $allocationProbe ([byte[]]@())
    if ($result.Status -ne 0) { throw "Console write error probe failed: $($result.Error)" }

    $terminal = @'
module app;
import builtin.console as console;
void main() {
    console.write("PROMPT>");
    string? v_text = console.readLine();
    console.writeError(`RESULT:${v_text ?? "null"}`);
    console.write("END>");
    string? v_end = console.readLine();
    if (v_end == null) {
        string? v_again = console.readLine();
        if (v_again == null) {
            console.write("EOF-YES");
        } else {
            console.write("EOF-AGAIN-NO");
        }
    } else {
        string? v_afterPartial = console.readLine();
        if (v_end == "last" && v_afterPartial == null) {
            console.write("PART-YES");
        } else {
            console.write("EOF-NO");
        }
    }
}
'@
    Build-Program $terminal
    $terminalApp = Join-Path $dir 'terminal-app.exe'
    & $Tcc '-std=c99' '-DVO4_RUNTIME_VALIDATE' '-I' $dir '-o' $terminalApp `
        (Join-Path $PSScriptRoot 'console_terminal_app.c')
    if ($LASTEXITCODE) { throw 'Windows pseudo-console program build failed' }
    $terminalProbe = Join-Path $dir 'terminal-probe.exe'
    & $Tcc '-std=c99' '-o' $terminalProbe (Join-Path $PSScriptRoot 'console_terminal_probe.c')
    if ($LASTEXITCODE) { throw 'Windows pseudo-console probe build failed' }
    & $terminalProbe $terminalApp
    if ($LASTEXITCODE -eq 77) {
        Write-Output 'SKIP Windows pseudo-console tests: API unavailable'
    } elseif ($LASTEXITCODE) {
        throw 'Windows pseudo-console input and output test failed'
    } else {
        & $terminalProbe $terminalApp 'partial'
        if ($LASTEXITCODE) { throw 'Windows pseudo-console partial line at EOF test failed' }
    }

    Write-Output 'PASS console line input, prompt flushing, Unicode, errors, and cleanup'
} finally {
    if (Test-Path -LiteralPath $dir) {
        Remove-Item -LiteralPath $dir -Recurse -Force
    }
}
