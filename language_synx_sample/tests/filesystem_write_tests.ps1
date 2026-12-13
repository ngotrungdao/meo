param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('filesystem-write-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$buildNumber = 0
$data = Join-Path $dir 'write.bin'
$unicodeName = 'caf' + [char]0xE9 + '.bin'
$unicode = Join-Path $dir $unicodeName
$priorFault = $env:VO4_FS_FAULT
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $app -Force | Out-Null

function Reset-WriteFiles {
    [IO.File]::WriteAllText($data, 'abcde', [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText($unicode, 'z', [Text.UTF8Encoding]::new($false))
}
function Build-WriteProbe($program) {
    $script:buildNumber++
    $includeDir = Join-Path $dir ("build-$script:buildNumber")
    New-Item -ItemType Directory -Path $includeDir | Out-Null
    $script:output = Join-Path $includeDir 'program.c'
    $script:probe = Join-Path $dir ("probe-$script:buildNumber.exe")
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem write emission failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem write probe build failed: $($result.Text)" }
}
function Assert-WriteFile($expected) {
    $actual = [IO.File]::ReadAllText($data)
    if ($actual -cne $expected) { throw "Unexpected file contents: $actual; expected $expected" }
}
function Assert-ExtendedFile {
    $bytes = [IO.File]::ReadAllBytes($data)
    if ($bytes.Length -ne 11 -or
        [Text.Encoding]::ASCII.GetString($bytes, 0, 7) -cne 'aXYdeXY' -or $bytes[10] -ne 88) {
        throw 'Filesystem extension did not preserve the prefix and requested byte'
    }
}

try {
    $program = @'
module app; import builtin.filesystem as fs;
exception Problem { int64 v_value; }
string pathArg() { print(11); return "write.bin"; }
int64 lengthArg() { print(22); return 2; }
int64 offsetArg() { print(33); return 1; }
int64 failLength() { print(44); throw Problem(7); }
int64 failOffset() { print(55); throw Problem(8); }
void main() {
    NativeBuffer s_buffer = new NativeBuffer(3);
    s_buffer[0] = 88; s_buffer[1] = 89; s_buffer[2] = 90;
    NativeBuffer s_read = new NativeBuffer(8);
    print(fs.writeAt(pathArg(), s_buffer, lengthArg(), offsetArg()));
    print(fs.readAt("write.bin", s_read, 0));
    print(s_read[0]); print(s_read[1]); print(s_read[2]); print(s_read[4]);
    print(fs.writeAt("write.bin", s_buffer, 2, 5));
    print(fs.readAt("write.bin", s_read, 0));
    print(s_read[5]); print(s_read[6]);
    print(fs.writeAt("write.bin", s_buffer, 1, 10));
    print(fs.readAt("write.bin", s_read, 10)); print(s_read[0]);
    NativeBuffer s_empty = new NativeBuffer(0);
    print(fs.writeAt("write.bin", s_empty, 0, 20));
    print(fs.readAt("write.bin", s_read, 11));
    print(s_buffer[0] == 88 && s_buffer[1] == 89 && s_buffer[2] == 90);
    print(fs.writeAt("UNICODEFILE", s_buffer, 1, 0));
    print(fs.readAt("UNICODEFILE", s_read, 0)); print(s_read[0]);
    try { fs.writeAt(pathArg(), s_buffer, failLength(), offsetArg()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    try { fs.writeAt(pathArg(), s_buffer, lengthArg(), failOffset()); }
    catch (Problem v_offsetProblem) { print(v_offsetProblem.v_value); }
    try { fs.writeAt("missing-write.bin", s_buffer, -1, 0); }
    catch (fs.FileError v_negativeLength) { print(v_negativeLength.v_operation); print(v_negativeLength.v_code == 87); }
    try { fs.writeAt("write.bin", s_buffer, 4, 0); }
    catch (fs.FileError v_largeLength) { print(v_largeLength.v_operation); }
    try { fs.writeAt("write.bin", s_buffer, 1, -1); }
    catch (fs.FileError v_negativeOffset) { print(v_negativeOffset.v_operation); }
    try { fs.writeAt("write.bin", s_buffer, 1, 9223372036854775807); }
    catch (fs.FileError v_range) { print(v_range.v_operation); print(v_range.v_code == 534); }
    try { fs.writeAt("missing-write.bin", s_empty, 0, 0); }
    catch (fs.FileError v_missing) { print(v_missing.v_operation); }
    try { fs.writeAt("missing-write.bin", s_buffer, 1, 0); }
    catch (fs.FileError v_missingNonzero) { print(v_missingNonzero.v_operation); }
    try { fs.writeAt(".", s_buffer, 1, 0); }
    catch (fs.FileError v_directory) { print(v_directory.v_operation == "open" || v_directory.v_operation == "type"); }
}
'@
    $program = $program.Replace('UNICODEFILE', $unicodeName)
    $expected = "11`n22`n33`n2`n5`n97`n88`n89`n101`n2`n7`n88`n89`n1`n1`n88`n0`n0`ntrue`n1`n1`n88`n11`n44`n7`n11`n22`n55`n8`nlength`ntrue`nlength`noffset`nrange`ntrue`nopen`nopen`ntrue"
    Build-WriteProbe $program
    Push-Location $dir
    try {
        Reset-WriteFiles
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Filesystem write probe failed: $($result.Text)"
        }
        Assert-ExtendedFile
        if ([IO.File]::ReadAllText($unicode) -cne 'X' -or
            (Test-Path -LiteralPath (Join-Path $dir 'missing-write.bin'))) {
            throw 'Filesystem write changed the wrong file or created a missing file'
        }
        for ($failure = 1; $failure -le 128; $failure++) {
            Reset-WriteFiles
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (object allocation|native buffer allocation|string allocation|exception storage) failed') {
                throw "Filesystem write allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 128) { throw 'Filesystem write allocation sweep exceeded its limit' }
    } finally { Pop-Location }

    $result = Invoke-Captured $Compiler @($source)
    if ($result.Status -ne 0) { throw "Filesystem source executable build failed: $($result.Text)" }
    Push-Location $dir
    try {
        Reset-WriteFiles
        $result = Invoke-Captured (Join-Path $app 'main.exe') @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Filesystem source executable failed: $($result.Text)"
        }
        Assert-ExtendedFile
    } finally { Pop-Location }

    $package = Join-Path $dir 'package'
    $packageApp = Join-Path $package 'src\app'
    New-Item -ItemType Directory -Path $packageApp -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $package 'vo4.toml'), "[package]`nname = 'app'`nkind = 'application'`n")
    [IO.File]::WriteAllText((Join-Path $packageApp 'main.vo4'), @'
module app; import builtin.filesystem { writeAt, FileError };
void main() {
    NativeBuffer s_buffer = new NativeBuffer(1); s_buffer[0] = 88;
    try { print(writeAt("write.bin", s_buffer, 1, 0)); }
    catch (FileError v_error) { print(v_error.v_operation); }
}
'@)
    Push-Location $package
    try { $result = Invoke-Captured $Compiler @('build') } finally { Pop-Location }
    if ($result.Status -ne 0) { throw "Filesystem write package build failed: $($result.Text)" }
    Push-Location $dir
    try {
        Reset-WriteFiles
        $result = Invoke-Captured (Join-Path $package 'build\app.exe') @()
        if ($result.Status -ne 0 -or $result.Text -cne '1') {
            throw "Filesystem write package failed: $($result.Text)"
        }
        Assert-WriteFile 'Xbcde'
    } finally { Pop-Location }

    $faultProgram = @'
module app; import builtin.filesystem as fs;
void main() {
    NativeBuffer s_buffer = new NativeBuffer(3);
    s_buffer[0] = 88; s_buffer[1] = 89; s_buffer[2] = 90;
    try { print(fs.writeAt("write.bin", s_buffer, 3, 1)); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode); print(s_buffer[0]);
    }
}
'@
    Build-WriteProbe $faultProgram
    $faults = @(
        @{ Name = 'open'; Output = "open`n5`nfalse`n0`n88"; File = 'abcde' },
        @{ Name = 'type'; Output = "type`n5`nfalse`n0`n88"; File = 'abcde' },
        @{ Name = 'nonseekable'; Output = "type`n50`nfalse`n0`n88"; File = 'abcde' },
        @{ Name = 'info'; Output = "type`n5`nfalse`n0`n88"; File = 'abcde' },
        @{ Name = 'seek'; Output = "seek`n5`nfalse`n0`n88"; File = 'abcde' },
        @{ Name = 'write'; Output = "write`n5`nfalse`n0`n88"; File = 'aXcde' },
        @{ Name = 'write-close'; Output = "write`n5`ntrue`n6`n88"; File = 'aXcde' },
        @{ Name = 'close'; Output = "close`n6`ntrue`n6`n88"; File = 'aXYZe' },
        @{ Name = 'short-write'; Output = '2'; File = 'aXYde' },
        @{ Name = 'zero-write'; Output = '0'; File = 'abcde' }
    )
    Push-Location $dir
    try {
        foreach ($fault in $faults) {
            Reset-WriteFiles
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output) {
                throw "Filesystem $($fault.Name) failure was incorrect: $($result.Text)"
            }
            Assert-WriteFile $fault.File
        }
        $env:VO4_FS_FAULT = 'write-close'
        for ($failure = 1; $failure -le 64; $failure++) {
            Reset-WriteFiles
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "write`n5`ntrue`n6`n88") { break }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (object allocation|native buffer allocation|string allocation|exception storage) failed') {
                throw "Filesystem write error allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 64) { throw 'Filesystem write error allocation sweep exceeded its limit' }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $zeroProgram = @'
module app; import builtin.filesystem as fs;
void main() {
    NativeBuffer s_buffer = new NativeBuffer(0);
    try { print(fs.writeAt("write.bin", s_buffer, 0, 8)); }
    catch (fs.FileError v_error) { print(v_error.v_operation); }
}
'@
    Build-WriteProbe $zeroProgram
    Push-Location $dir
    try {
        foreach ($case in @(
            @{ Fault = 'write'; Output = '0' },
            @{ Fault = 'open'; Output = 'open' },
            @{ Fault = 'seek'; Output = 'seek' },
            @{ Fault = 'close'; Output = 'close' }
        )) {
            Reset-WriteFiles
            $env:VO4_FS_FAULT = $case.Fault
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $case.Output) {
                throw "Zero-length write skipped $($case.Fault) handling: $($result.Text)"
            }
            Assert-WriteFile 'abcde'
        }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $rejections = @(
        @{ Call = 'fs.writeAt("write.bin", null, 1, 0)'; Error = 'requires a strong NativeBuffer local' },
        @{ Call = 'fs.writeAt("write.bin", s_buffer, "bad", 0)'; Error = 'expected int64' },
        @{ Call = 'fs.writeAt("write.bin", s_buffer, 1, "bad")'; Error = 'expected int64' },
        @{ Call = 'fs.writeAt("write.bin", s_buffer, 1)'; Error = 'too few arguments' },
        @{ Call = 'fs.writeAt("write.bin", s_buffer, 1, 0, 0)'; Error = 'too many arguments' }
    )
    foreach ($case in $rejections) {
        $bad = 'module app; import builtin.filesystem as fs; void main() { NativeBuffer s_buffer = new NativeBuffer(1); ' +
               $case.Call + '; }'
        [IO.File]::WriteAllText($source, $bad)
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Filesystem invalid write was not rejected ($($case.Error)): $($result.Text)"
        }
    }

    $textProgram = @'
module app; import builtin.filesystem as fs;
exception Problem { int64 v_value; }
class State {
    static string v_path = "captured" + ".txt";
    static string change() { State.v_path = "wrong.txt"; return "safe"; }
}
string pathArg() { print(11); return "text.txt"; }
string textArg() { print(22); return "hello"; }
string failText() { print(33); throw Problem(7); }
void main() {
    fs.writeText(pathArg(), textArg());
    print(fs.readText("text.txt"));
    fs.writeText("text.txt", "a longer old value");
    fs.writeText("text.txt", "short");
    print(fs.readText("text.txt"));
    fs.writeText("empty.txt", "");
    print(fs.readText("empty.txt").byteLength());
    fs.writeText("nul-copy.txt", fs.readText("nul-source.txt"));
    print(fs.readText("nul-copy.txt").byteLength());
    fs.writeText("bom-copy.txt", fs.readText("bom-source.txt"));
    fs.writeText("UNICODEFILE", "TEXTVALUE");
    print(fs.readText("UNICODEFILE") == "TEXTVALUE");
    fs.writeText("large-copy.txt", fs.readText("large-source.txt"));
    print(fs.readText("large-copy.txt").byteLength());
    print(fs.readText("large-copy.txt") == fs.readText("large-source.txt"));
    fs.writeText("text.txt", fs.readText("text.txt"));
    print(fs.readText("text.txt"));
    fs.writeText(State.v_path, State.change());
    print(fs.readText("captured.txt"));
    try { fs.writeText(pathArg(), failText()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    print(fs.readText("text.txt"));
    try { fs.writeText("", "x"); }
    catch (fs.FileError v_pathError) { print(v_pathError.v_operation); }
    try { fs.writeText("missing-parent\\file.txt", "x"); }
    catch (fs.FileError v_openError) { print(v_openError.v_operation); }
    try { fs.writeText(".", "x"); }
    catch (fs.FileError v_directoryError) { print(v_directoryError.v_operation == "open" || v_directoryError.v_operation == "type"); }
}
'@
    $textValue = 'caf' + [char]0xE9 + '!'
    $textProgram = $textProgram.Replace('UNICODEFILE', $unicodeName).Replace('TEXTVALUE', $textValue)
    [IO.File]::WriteAllBytes((Join-Path $dir 'nul-source.txt'), [byte[]]@(0x61, 0, 0x62))
    [IO.File]::WriteAllBytes((Join-Path $dir 'bom-source.txt'), [byte[]]@(0xef, 0xbb, 0xbf, 0x61))
    [IO.File]::WriteAllText((Join-Path $dir 'large-source.txt'), ('x' * 9000), [Text.UTF8Encoding]::new($false))
    Build-WriteProbe $textProgram
    Push-Location $dir
    try {
        $expectedText = "11`n22`nhello`nshort`n0`n3`ntrue`n9000`ntrue`nshort`nsafe`n11`n33`n7`nshort`npath`nopen`ntrue"
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne $expectedText) {
            throw "Filesystem text write probe failed: $($result.Text)"
        }
        $nulBytes = [IO.File]::ReadAllBytes((Join-Path $dir 'nul-copy.txt'))
        $bomBytes = [IO.File]::ReadAllBytes((Join-Path $dir 'bom-copy.txt'))
        $unicodeBytes = [IO.File]::ReadAllBytes($unicode)
        if ($nulBytes.Length -ne 3 -or $nulBytes[0] -ne 97 -or $nulBytes[1] -ne 0 -or $nulBytes[2] -ne 98 -or
            [Convert]::ToBase64String($bomBytes) -cne [Convert]::ToBase64String([byte[]]@(0xef, 0xbb, 0xbf, 0x61)) -or
            [Convert]::ToBase64String($unicodeBytes) -cne [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($textValue)) -or
            (Test-Path -LiteralPath (Join-Path $dir 'wrong.txt'))) {
            throw 'Filesystem text write did not preserve the bytes or evaluated path'
        }
        for ($failure = 1; $failure -le 128; $failure++) {
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expectedText) { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Filesystem text write allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 128) { throw 'Filesystem text write allocation sweep exceeded its limit' }
    } finally { Pop-Location }

    $textFaultProgram = @'
module app; import builtin.filesystem { writeText, FileError };
void main() {
    try { writeText("write.bin", "XYZ"); print("ok"); }
    catch (FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
'@
    Build-WriteProbe $textFaultProgram
    Push-Location $dir
    try {
        foreach ($fault in @(
            @{ Name = 'open'; Output = "open`n5`nfalse`n0"; File = 'abcde' },
            @{ Name = 'type-close'; Output = "type`n5`ntrue`n6"; File = '' },
            @{ Name = 'info'; Output = "type`n5`nfalse`n0"; File = '' },
            @{ Name = 'write'; Output = "write`n5`nfalse`n0"; File = 'X' },
            @{ Name = 'write-close'; Output = "write`n5`ntrue`n6"; File = 'X' },
            @{ Name = 'close'; Output = "close`n6`ntrue`n6"; File = 'XYZ' },
            @{ Name = 'short-write'; Output = 'ok'; File = 'XYZ' },
            @{ Name = 'zero-write'; Output = "write`n29`nfalse`n0"; File = '' }
        )) {
            Reset-WriteFiles
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output) {
                throw "Filesystem text write $($fault.Name) failure was incorrect: $($result.Text)"
            }
            Assert-WriteFile $fault.File
        }
        $env:VO4_FS_FAULT = 'write-close'
        for ($failure = 1; $failure -le 64; $failure++) {
            Reset-WriteFiles
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "write`n5`ntrue`n6") { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Filesystem text write error allocation failure $failure leaked: $($result.Text)"
            }
        }
        if ($failure -gt 64) { throw 'Filesystem text write error allocation sweep exceeded its limit' }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $emptyTextProgram = @'
module app; import builtin.filesystem;
void main() {
    try { filesystem.writeText("write.bin", ""); print("ok"); }
    catch (filesystem.FileError v_error) { print(v_error.v_operation); }
}
'@
    Build-WriteProbe $emptyTextProgram
    Push-Location $dir
    try {
        foreach ($case in @(
            @{ Fault = 'write'; Output = 'ok'; File = '' },
            @{ Fault = 'open'; Output = 'open'; File = 'abcde' },
            @{ Fault = 'close'; Output = 'close'; File = '' }
        )) {
            Reset-WriteFiles
            $env:VO4_FS_FAULT = $case.Fault
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $case.Output) {
                throw "Empty text write skipped $($case.Fault) handling: $($result.Text)"
            }
            Assert-WriteFile $case.File
        }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }
    foreach ($case in @(
        @{ Call = 'fs.writeText("write.bin", 1)'; Error = 'expected string' },
        @{ Call = 'fs.writeText(1, "text")'; Error = 'expected string' },
        @{ Call = 'fs.writeText("write.bin")'; Error = 'too few arguments' },
        @{ Call = 'fs.writeText("write.bin", "text", 1)'; Error = 'too many arguments' }
    )) {
        [IO.File]::WriteAllText($source, ('module app; import builtin.filesystem as fs; void main() { ' + $case.Call + '; }'))
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Filesystem invalid text write was not rejected ($($case.Error)): $($result.Text)"
        }
    }
    Write-Output 'PASS filesystem binary and text writes, failures, and cleanup'
} finally {
    $env:VO4_FS_FAULT = $priorFault
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
