param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$ErrorActionPreference = 'Stop'
$dir = Join-Path (Get-Location) ('utf8-streaming-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$generated = Join-Path $dir 'program.c'
$probe = Join-Path $dir 'probe.exe'
New-Item -ItemType Directory -Path $app -Force | Out-Null

function Build-Utf8Probe([string]$text, [string[]]$defines = @()) {
    [IO.File]::WriteAllText($source, $text, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $generated)
    if ($result.Status -ne 0) { throw "UTF-8 compilation failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc (@('-std=c99', '-DVO4_RUNTIME_VALIDATE') + $defines + @('-I', $dir,
        '-o', $probe, (Join-Path $PSScriptRoot 'allocation_probe.c')))
    if ($result.Status -ne 0) { throw "UTF-8 probe build failed: $($result.Text)" }
}

try {
    Build-Utf8Probe ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'utf8_streaming.vo4')))
    $result = Invoke-Captured $probe @()
    $expected = (@('true') * 11) -join "`n"
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "UTF-8 behavior or cleanup failed: $($result.Status) $($result.Text)"
    }

    $validationProbe = Join-Path $dir 'validation-probe.exe'
    $result = Invoke-Captured $Tcc @('-std=c99', '-I', $dir, '-o', $validationProbe,
        (Join-Path $PSScriptRoot 'utf8_streaming_probe.c'))
    if ($result.Status -ne 0) { throw "UTF-8 validation probe build failed: $($result.Text)" }
    $result = Invoke-Captured $validationProbe @()
    if ($result.Status -ne 0 -or $result.Text -cne 'PASS streaming UTF-8 validation against whole-string validator') {
        throw "UTF-8 validation probe failed: $($result.Status) $($result.Text)"
    }
    Write-Output $result.Text

    Build-Utf8Probe @'
module app; import builtin.native as native;
void main() {
    native.Utf8Decoder s_decoder = new native.Utf8Decoder();
    NativeBuffer s_buffer = new NativeBuffer(3);
    s_buffer[0] = 226; s_buffer[1] = 65; s_buffer[2] = 172;
    s_decoder.decode(s_buffer, 0, 1);
    try { s_decoder.decode(s_buffer, 1, 1); }
    catch (native.NativeStringError v_error) { print(v_error.v_reason); }
    s_buffer[1] = 130;
    print(s_decoder.decode(s_buffer, 1, 2).byteLength());
    s_decoder.finish();
}
'@
    $seenStringFailure = $false
    $seenExceptionFailure = $false
    for ($failure = 1; $failure -le 64; $failure++) {
        $result = Invoke-Captured $probe @("$failure")
        if ($result.Status -eq 0 -and $result.Text -ceq "utf8`n3") { break }
        if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (.*allocation|exception storage) failed') {
            throw "UTF-8 allocation failure $failure leaked or failed incorrectly: $($result.Status) $($result.Text)"
        }
        if ($result.Text -match 'string allocation failed') { $seenStringFailure = $true }
        if ($result.Text -match 'exception storage failed') { $seenExceptionFailure = $true }
    }
    if ($failure -gt 64 -or !$seenStringFailure -or !$seenExceptionFailure) {
        throw 'UTF-8 allocation sweep did not exercise string and exception allocation failures'
    }
    Write-Output "PASS streaming UTF-8 conversion and cleanup ($($failure - 1) allocation failures)"

    Build-Utf8Probe @'
module app; import builtin.native as native;
void main() {
    native.Utf8Decoder s_decoder = new native.Utf8Decoder();
    NativeBuffer s_buffer = new NativeBuffer(3);
    s_buffer[0] = 226; s_buffer[1] = 130; s_buffer[2] = 172;
    int64 v_index = 0;
    while (v_index < 10000) {
        s_decoder.decode(s_buffer, 0, 1);
        s_decoder.decode(s_buffer, 1, 2);
        v_index = v_index + 1;
    }
    s_decoder.finish();
    print(v_index == 10000);
}
'@ @('-DUTF8_STREAM_BOUND_PROBE')
    $result = Invoke-Captured $probe @()
    if ($result.Status -ne 0 -or $result.Text -cne 'true') {
        throw "UTF-8 bounded-memory probe failed: $($result.Status) $($result.Text)"
    }
    Write-Output 'PASS streaming UTF-8 bounded memory'

    Build-Utf8Probe @'
module app;
class Item {}
class Helper<T : object> {
    static int64 encode<U : value>(U v_value) {
        NativeBuffer s_buffer = new NativeBuffer(3);
        return s_buffer.writeUtf8("ok", 0, 0);
    }
}
void main() { print(Helper<Item>.encode(1) == 2); }
'@
    $result = Invoke-Captured $probe @()
    if ($result.Status -ne 0 -or $result.Text -cne 'true') {
        throw "UTF-8 conversion inside a generic static method failed: $($result.Status) $($result.Text)"
    }
    Write-Output 'PASS UTF-8 conversion in generic static methods'

    $invalidPrograms = @(
        'module app; import builtin.native as n; void main() { n.Utf8Decoder w_bad; }',
        'module app; import builtin.native as n; void bad(n.Utf8Decoder s_bad) {} void main() {}',
        'module app; import builtin.native as n; class Bad { n.Utf8Decoder s_bad; } void main() {}'
    )
    foreach ($program in $invalidPrograms) {
        [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $generated)
        if ($result.Status -eq 0 -or $result.Text -notmatch 'strong local') {
            throw "Invalid decoder ownership was not rejected: $($result.Text)"
        }
    }
    Write-Output 'PASS UTF-8 decoder ownership restrictions'
} finally {
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
