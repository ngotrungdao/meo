param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('filesystem-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$probe = Join-Path $dir 'probe.exe'
$direct = Join-Path $dir 'direct.exe'
$originalFault = $env:VO4_FS_FAULT
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $app -Force | Out-Null
$buildNumber = 0
function New-FilesystemOutput {
    $script:buildNumber++
    $script:includeDir = Join-Path $dir ("build-$script:buildNumber")
    New-Item -ItemType Directory -Path $script:includeDir | Out-Null
    $script:output = Join-Path $script:includeDir 'program.c'
}
try {
    $program = @'
module app;
import builtin.filesystem as fs;
import filesystem as userfs;
import builtin as userbuilt;
exception FileError { int64 v_value; }
exception Problem { int64 v_value; }
class File {}
string pathArg() { print(111); return "data.txt"; }
int64 offsetArg() { print(222); return 1; }
int64 throwOffset() { throw Problem(7); }
void main() {
    print(userfs.value());
    print(userbuilt.value());
    NativeBuffer s_buffer = new NativeBuffer(3);
    print(fs.readAt("data.txt", s_buffer, 1));
    print(s_buffer[0]);
    print(s_buffer[2]);
    print(fs.readAt("data.txt", s_buffer, 4));
    print(s_buffer[0]);
    print(fs.readAt("data.txt", s_buffer, 5));
    NativeBuffer s_empty = new NativeBuffer(0);
    print(fs.readAt("data.txt", s_empty, 0));
    print(fs.readAt("data.txt", s_empty, 5));
    try { fs.readAt("missing.txt", s_empty, 0); }
    catch (fs.FileError v_emptyError) { print(v_emptyError.v_operation); }
    print(fs.readAt("UNICODEFILE", s_buffer, 0));
    print(s_buffer[0]);
    print(fs.readAt(pathArg(), s_buffer, offsetArg()));
    try { fs.readAt(pathArg(), s_buffer, throwOffset()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    try { fs.readAt("missing.txt", s_buffer, 0); }
    catch (fs.FileError v_error) { print(v_error.v_operation); print(v_error.v_code > 0); }
    try { fs.readAt("data.txt", s_buffer, -1); }
    catch (fs.FileError v_offsetError) { print(v_offsetError.v_operation); }
    try { fs.readAt(".", s_buffer, 0); }
    catch (fs.FileError v_directoryError) { print(v_directoryError.v_operation); }
}
'@
    $unicodeName = 'caf' + [char]0xE9 + '.txt'
    $program = $program.Replace('UNICODEFILE', $unicodeName)
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $dir 'data.txt'), 'abcde', [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $dir $unicodeName), 'z', [Text.UTF8Encoding]::new($false))
    $userModule = Join-Path $dir 'filesystem'
    New-Item -ItemType Directory -Path $userModule | Out-Null
    [IO.File]::WriteAllText((Join-Path $userModule 'main.vo4'),
        'module filesystem; import builtin.filesystem as built; public exception FileError { int64 v_value; } public int64 value() { return 42; }')
    $userBuiltin = Join-Path $dir 'builtin'
    New-Item -ItemType Directory -Path $userBuiltin | Out-Null
    [IO.File]::WriteAllText((Join-Path $userBuiltin 'main.vo4'),
        'module builtin; public int64 value() { return 1; }')
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem emission failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem probe build failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_FS_DIRECT_PROBE', '-I', $includeDir, '-o', $direct,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem input probe build failed: $($result.Text)" }
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        $expected = "42`n1`n3`n98`n100`n1`n101`n0`n0`n0`nopen`n1`n122`n111`n222`n3`n111`n7`nopen`ntrue`noffset`ntype"
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Filesystem probe failed: $($result.Text)"
        }
        $result = Invoke-Captured $direct @()
        if ($result.Status -ne 0) { throw "Filesystem input probe failed: $($result.Text)" }
        for ($failure = 1; $failure -le 128; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (object allocation|native buffer allocation|string allocation|exception storage) failed') {
                throw "Filesystem allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 128) { throw 'Filesystem allocation sweep exceeded its limit' }
    } finally { Pop-Location }

    $faultProgram = @'
module app; import builtin.filesystem as fs;
void main() {
    NativeBuffer s_buffer = new NativeBuffer(1);
    try { fs.readAt("data.txt", s_buffer, 0); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation);
        print(v_error.v_code);
        print(v_error.v_closeFailed);
        print(v_error.v_closeCode);
        print(s_buffer[0]);
    }
}
'@
    [IO.File]::WriteAllText($source, $faultProgram, [Text.UTF8Encoding]::new($false))
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem fault emission failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-fault.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem fault probe build failed: $($result.Text)" }
    $priorFault = $env:VO4_FS_FAULT
    Push-Location $dir
    try {
        $faults = @(
            @{ Name = 'open'; Output = "open`n5`nfalse`n0`n0" },
            @{ Name = 'type'; Output = "type`n5`nfalse`n0`n0" },
            @{ Name = 'nonseekable'; Output = "type`n50`nfalse`n0`n0" },
            @{ Name = 'info'; Output = "type`n5`nfalse`n0`n0" },
            @{ Name = 'seek'; Output = "seek`n5`nfalse`n0`n0" },
            @{ Name = 'read'; Output = "read`n5`nfalse`n0`n123" },
            @{ Name = 'close'; Output = "close`n6`ntrue`n6`n97" },
            @{ Name = 'read-close'; Output = "read`n5`ntrue`n6`n123" }
        )
        foreach ($fault in $faults) {
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output) {
                throw "Filesystem $($fault.Name) failure was incorrect: $($result.Text)"
            }
        }
        $env:VO4_FS_FAULT = 'read-close'
        for ($failure = 1; $failure -le 64; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "read`n5`ntrue`n6`n123") { break }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (object allocation|native buffer allocation|string allocation|exception storage) failed') {
                throw "Filesystem error allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 64) { throw 'Filesystem error allocation sweep exceeded its limit' }
    } finally {
        $env:VO4_FS_FAULT = $priorFault
        Pop-Location
    }

    $package = Join-Path $dir 'package'
    $packageApp = Join-Path $package 'src\app'
    $packageUser = Join-Path $package 'src\filesystem'
    $packageBuiltin = Join-Path $package 'src\builtin'
    New-Item -ItemType Directory -Path $packageApp, $packageUser, $packageBuiltin -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $package 'vo4.toml'),
        "[package]`nname = 'app'`nkind = 'application'`n")
    [IO.File]::WriteAllText((Join-Path $packageApp 'main.vo4'), $program, [Text.UTF8Encoding]::new($false))
    [IO.File]::Copy((Join-Path $userModule 'main.vo4'), (Join-Path $packageUser 'main.vo4'))
    [IO.File]::Copy((Join-Path $userBuiltin 'main.vo4'), (Join-Path $packageBuiltin 'main.vo4'))
    Push-Location $package
    try { $result = Invoke-Captured $Compiler @('build') } finally { Pop-Location }
    if ($result.Status -ne 0) { throw "Filesystem package build failed: $($result.Text)" }
    Push-Location $dir
    try {
        $result = Invoke-Captured (Join-Path $package 'build\app.exe') @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Filesystem package execution failed: $($result.Text)"
        }
    } finally { Pop-Location }

    $selections = @'
module app; import builtin.filesystem { readAt, FileError };
void main() {
    NativeBuffer s_buffer = new NativeBuffer(1);
    print(readAt("data.txt", s_buffer, 0));
    try { readAt("missing.txt", s_buffer, 0); }
    catch (FileError v_error) { print(v_error.v_operation); }
}
'@
    [IO.File]::WriteAllText($source, $selections)
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem selective import failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-selective.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem selective probe failed: $($result.Text)" }
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne "1`nopen") {
            throw "Filesystem selective import execution failed: $($result.Text)"
        }
    } finally { Pop-Location }

    [IO.File]::WriteAllText($source, 'module app; import builtin.filesystem; void main() { NativeBuffer s_buffer = new NativeBuffer(1); print(filesystem.readAt("data.txt", s_buffer, 0)); }')
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem default import failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-default.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem default import probe failed: $($result.Text)" }
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne '1') {
            throw "Filesystem default import execution failed: $($result.Text)"
        }
    } finally { Pop-Location }

    $rejections = @(
        @{ Call = 'fs.readAt("data.txt", null, 0)'; Error = 'requires a strong NativeBuffer local' },
        @{ Call = 'fs.readAt("data.txt", s_buffer, "bad")'; Error = 'expected int64' },
        @{ Call = 'fs.readAt("data.txt", s_buffer)'; Error = 'too few arguments' },
        @{ Call = 'fs.readAt("data.txt", s_buffer, 0, 1)'; Error = 'too many arguments' }
    )
    foreach ($case in $rejections) {
        $bad = 'module app; import builtin.filesystem as fs; void main() { NativeBuffer s_buffer = new NativeBuffer(1); ' +
               $case.Call + '; }'
        [IO.File]::WriteAllText($source, $bad)
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Filesystem invalid call was not rejected ($($case.Error)): $($result.Text)"
        }
    }
    $textProgram = @'
module app; import builtin.filesystem as fs;
exception Problem { int64 v_value; }
string pathArg() { print(111); return "data.txt"; }
int64 limitArg() { print(222); return 5; }
int64 throwLimit() { throw Problem(7); }
void showError(string v_path, int64 v_limit) {
    try { string v_text = fs.readText(v_path, v_limit); print(v_text.byteLength()); }
    catch (fs.FileError v_error) { print(v_error.v_operation); }
}
void showAllError(string v_path) {
    try { string v_text = fs.readText(v_path); print(v_text.byteLength()); }
    catch (fs.FileError v_error) { print(v_error.v_operation); }
}
void main() {
    string v_first = fs.readText("data.txt", 5);
    string v_second = fs.readText("data.txt");
    print(v_first == "abcde" && v_second == v_first);
    print(fs.readText("empty.txt", 0).byteLength());
    print(fs.readText("empty.txt").byteLength());
    print(fs.readText("utf8.txt", 6).byteLength());
    print(fs.readText("utf8.txt", 6));
    string v_edge = fs.readText("utf8-edge.txt");
    print(v_edge.byteLength() == 4099 && v_edge.codePointCount() == 4096);
    string v_nul = fs.readText("nul.txt");
    print(v_nul.byteLength() == 3 && v_nul.contains("b"));
    print(v_nul);
    print(fs.readText(pathArg()) == "abcde");
    print(fs.readText(pathArg(), limitArg()));
    try { fs.readText(pathArg(), throwLimit()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    showError("data.txt", 4);
    showError("data.txt", 0);
    showError("data.txt", -1);
    showError("bad.txt", 100);
    showError("truncated.txt", 100);
    showError("missing.txt", 0);
    showError(".", 100);
    showAllError("bad.txt");
    showAllError("truncated.txt");
    showAllError("missing.txt");
    showAllError(".");
    print(fs.readText("large.txt").byteLength());
}
'@
    [IO.File]::WriteAllText($source, $textProgram, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllBytes((Join-Path $dir 'empty.txt'), [byte[]]@())
    [IO.File]::WriteAllBytes((Join-Path $dir 'utf8.txt'), [byte[]]@(0x63, 0x61, 0x66, 0xc3, 0xa9, 0x21))
    [IO.File]::WriteAllBytes((Join-Path $dir 'utf8-edge.txt'), [byte[]](@(0x78) * 4095 + @(0xf0, 0x9f, 0x98, 0x80)))
    [IO.File]::WriteAllBytes((Join-Path $dir 'nul.txt'), [byte[]]@(0x61, 0, 0x62))
    [IO.File]::WriteAllBytes((Join-Path $dir 'bad.txt'), [byte[]]@(0xc0, 0xaf))
    [IO.File]::WriteAllBytes((Join-Path $dir 'truncated.txt'), [byte[]]@(0xf0, 0x9f, 0x98))
    [IO.File]::WriteAllText((Join-Path $dir 'large.txt'), ('x' * 9000), [Text.UTF8Encoding]::new($false))
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Text read emission failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-text.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Text read probe build failed: $($result.Text)" }
    $expectedText = "true`n0`n0`n6`ncaf$([char]0xe9)!`ntrue`ntrue`na$([char]0)b`n111`ntrue`n111`n222`nabcde`n111`n7`nlimit`nlimit`nlength`nencoding`nencoding`nopen`ntype`nencoding`nencoding`nopen`ntype`n9000"
    Push-Location $dir
    try {
        foreach ($selected in @('', 'short-read')) {
            $env:VO4_FS_FAULT = $selected
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $expectedText) {
                throw "Text read execution failed ($selected): $($result.Text)"
            }
        }
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        for ($failure = 1; $failure -le 128; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expectedText) { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Text read allocation failure $failure leaked or failed unexpectedly: $($result.Text)"
            }
        }
        if ($failure -gt 128) { throw 'Text read allocation sweep exceeded its limit' }
    } finally { Pop-Location }

    $textFaultProgram = @'
module app; import builtin.filesystem as fs;
void main() {
    try { print(fs.readText("large.txt").byteLength()); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
'@
    [IO.File]::WriteAllText($source, $textFaultProgram)
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Text read fault emission failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-text-fault.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Text read fault probe build failed: $($result.Text)" }
    Push-Location $dir
    try {
        $textFaults = @(
            @{ Name = 'open'; Output = "open`n5`nfalse`n0" },
            @{ Name = 'type-close'; Output = "type`n5`ntrue`n6" },
            @{ Name = 'read-after-first'; Output = "read`n5`nfalse`n0" },
            @{ Name = 'read-close'; Output = "read`n5`ntrue`n6" },
            @{ Name = 'close'; Output = "close`n6`ntrue`n6" }
        )
        foreach ($fault in $textFaults) {
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output) {
                throw "Text read $($fault.Name) failure was incorrect: $($result.Text)"
            }
        }
        $env:VO4_FS_FAULT = 'read-after-first'
        for ($failure = 1; $failure -le 64; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "read`n5`nfalse`n0") { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Text read error allocation failure $failure leaked: $($result.Text)"
            }
        }
        if ($failure -gt 64) { throw 'Text read error allocation sweep exceeded its limit' }
        $env:VO4_FS_FAULT = 'close'
        $sawCleanupClose = $false
        for ($failure = 1; $failure -le 64; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "close`n6`ntrue`n6") { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Text read close allocation failure $failure leaked: $($result.Text)"
            }
            if ($result.Text -match 'VO4 file close failed: 6') { $sawCleanupClose = $true }
        }
        if ($failure -gt 64) { throw 'Text read close allocation sweep exceeded its limit' }
        if (!$sawCleanupClose) { throw 'Text read fatal cleanup did not report the injected close failure' }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $textSelections = @'
module app; import builtin.filesystem { readText, FileError };
void main() {
    print(readText("data.txt", 5));
    print(readText("data.txt"));
    try { readText("missing.txt"); }
    catch (FileError v_error) { print(v_error.v_operation); }
}
'@
    [IO.File]::WriteAllText($source, $textSelections)
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Text read selective import failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-text-selective.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Text read selective import probe failed: $($result.Text)" }
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne "abcde`nabcde`nopen") {
            throw "Text read selective import execution failed: $($result.Text)"
        }
    } finally { Pop-Location }

    $closeErrors = @'
module app; import builtin.filesystem;
void read(string v_path, int64 v_limit) {
    try {
        if (v_limit == 10) { filesystem.readText(v_path); }
        else { filesystem.readText(v_path, v_limit); }
    }
    catch (filesystem.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
void main() { read("bad.txt", 10); read("data.txt", 4); }
'@
    [IO.File]::WriteAllText($source, $closeErrors)
    New-FilesystemOutput
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Text read close error emission failed: $($result.Text)" }
    $probe = Join-Path $dir 'probe-text-close.exe'
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Text read close error probe failed: $($result.Text)" }
    Push-Location $dir
    try {
        $env:VO4_FS_FAULT = 'close'
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne "encoding`ntrue`n6`nlimit`ntrue`n6") {
            throw "Text read primary and close failures were incorrect: $($result.Text)"
        }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }
    foreach ($case in @(
        @{ Call = 'fs.readText("data.txt", "bad")'; Error = 'expected int64' },
        @{ Call = 'fs.readText()'; Error = 'too few arguments' },
        @{ Call = 'fs.readText("data.txt", 1, 2)'; Error = 'too many arguments' }
    )) {
        [IO.File]::WriteAllText($source, ('module app; import builtin.filesystem as fs; void main() { ' + $case.Call + '; }'))
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Text read invalid call was not rejected ($($case.Error)): $($result.Text)"
        }
    }
    Write-Output 'PASS filesystem bounded binary and UTF-8 reads, failures, and cleanup'
} finally {
    $env:VO4_FS_FAULT = $originalFault
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
