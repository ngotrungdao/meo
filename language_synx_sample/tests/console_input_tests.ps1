param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$ErrorActionPreference = 'Stop'
$dir = Join-Path ([IO.Path]::GetTempPath()) ('vo4-console-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$generated = Join-Path $dir 'program.c'
$program = Join-Path $dir 'program.exe'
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
    Write-Output 'PASS console line input, EOF, UTF-8, and error handling'
} finally {
    if (Test-Path -LiteralPath $dir) {
        Remove-Item -LiteralPath $dir -Recurse -Force
    }
}
