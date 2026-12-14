param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('filesystem-save-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$target = Join-Path $dir 'target.txt'
$unicodeName = 'caf' + [char]0xE9 + '.txt'
$priorFault = $env:VO4_FS_FAULT
$buildNumber = 0
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $app, (Join-Path $dir 'nested') -Force | Out-Null

function Build-SaveProbe($program) {
    $script:buildNumber++
    $includeDir = Join-Path $dir ("build-$script:buildNumber")
    New-Item -ItemType Directory -Path $includeDir | Out-Null
    $output = Join-Path $includeDir 'program.c'
    $script:probe = Join-Path $dir ("probe-$script:buildNumber.exe")
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Save text emission failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $includeDir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Save text probe build failed: $($result.Text)" }
}
function Reset-SaveTarget {
    [IO.File]::WriteAllText($target, 'old', [Text.UTF8Encoding]::new($false))
}
function Assert-SaveTarget($expected) {
    $actual = [IO.File]::ReadAllText($target, [Text.UTF8Encoding]::new($false, $true))
    if ($actual -cne $expected) { throw "Save target was '$actual', expected '$expected'" }
}
function Get-SaveTemps {
    foreach ($folder in @($dir, (Join-Path $dir 'nested'))) {
        Get-ChildItem -LiteralPath $folder -Filter '.vo4save-*.tmp' -File -Force
    }
}
function Assert-NoSaveTemps {
    $temps = @(Get-SaveTemps)
    if ($temps.Count) { throw "Save left temporary files: $($temps.Name -join ', ')" }
}

try {
    $program = @'
module app; import builtin.filesystem as fs;
exception Problem { int64 v_value; }
class State {
    static string v_path = "captured" + ".txt";
    static string change() { State.v_path = "wrong.txt"; return "safe"; }
}
string pathArg() { print(11); return "target.txt"; }
string textArg() { print(22); return "new value"; }
string failText() { print(33); throw Problem(7); }
void main() {
    fs.saveText(pathArg(), textArg());
    print(fs.readText("target.txt"));
    fs.saveText("new.txt", "created");
    print(fs.readText("new.txt"));
    fs.saveText("new.txt", "");
    print(fs.readText("new.txt").byteLength());
    fs.saveText("UNICODEFILE", "TEXTVALUE");
    print(fs.readText("UNICODEFILE") == "TEXTVALUE");
    fs.saveText("nested\\inside.txt", "nested");
    print(fs.readText("nested\\inside.txt"));
    fs.saveText("nul-copy.txt", fs.readText("nul-source.txt"));
    fs.saveText("bom-copy.txt", fs.readText("bom-source.txt"));
    fs.saveText("large-copy.txt", fs.readText("large-source.txt"));
    print(fs.readText("large-copy.txt") == fs.readText("large-source.txt"));
    fs.saveText("target.txt", fs.readText("target.txt"));
    print(fs.readText("target.txt"));
    fs.saveText(State.v_path, State.change());
    print(fs.readText("captured.txt"));
    try { fs.saveText(pathArg(), failText()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    print(fs.readText("target.txt"));
    try { fs.saveText("", "x"); }
    catch (fs.FileError v_pathError) { print(v_pathError.v_operation); }
    try { fs.saveText("missing-parent\\file.txt", "x"); }
    catch (fs.FileError v_openError) { print(v_openError.v_operation); }
    try { fs.saveText(".", "x"); }
    catch (fs.FileError v_directoryError) { print(v_directoryError.v_operation == "path" || v_directoryError.v_operation == "rename"); }
    try { fs.saveText("nested", "x"); }
    catch (fs.FileError v_nestedError) { print(v_nestedError.v_operation == "rename"); }
}
'@
    $textValue = 'caf' + [char]0xE9 + '!'
    $program = $program.Replace('UNICODEFILE', $unicodeName).Replace('TEXTVALUE', $textValue)
    [IO.File]::WriteAllBytes((Join-Path $dir 'nul-source.txt'), [byte[]]@(0x61, 0, 0x62))
    [IO.File]::WriteAllBytes((Join-Path $dir 'bom-source.txt'), [byte[]]@(0xef, 0xbb, 0xbf, 0x61))
    [IO.File]::WriteAllText((Join-Path $dir 'large-source.txt'), ('x' * 9000), [Text.UTF8Encoding]::new($false))
    Build-SaveProbe $program
    $expected = "11`n22`nnew value`ncreated`n0`ntrue`nnested`ntrue`nnew value`nsafe`n11`n33`n7`nnew value`npath`nopen`ntrue`ntrue"
    Push-Location $dir
    try {
        Reset-SaveTarget
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) { throw "Save text probe failed: $($result.Text)" }
        Assert-NoSaveTemps
        $nul = [IO.File]::ReadAllBytes((Join-Path $dir 'nul-copy.txt'))
        $bom = [IO.File]::ReadAllBytes((Join-Path $dir 'bom-copy.txt'))
        $unicode = [IO.File]::ReadAllBytes((Join-Path $dir $unicodeName))
        if ([Convert]::ToBase64String($nul) -cne [Convert]::ToBase64String([byte[]]@(0x61, 0, 0x62)) -or
            [Convert]::ToBase64String($bom) -cne [Convert]::ToBase64String([byte[]]@(0xef, 0xbb, 0xbf, 0x61)) -or
            [Convert]::ToBase64String($unicode) -cne [Convert]::ToBase64String([Text.Encoding]::UTF8.GetBytes($textValue)) -or
            (Test-Path -LiteralPath (Join-Path $dir 'wrong.txt'))) {
            throw 'Save did not preserve the bytes or evaluated path'
        }
        for ($failure = 1; $failure -le 160; $failure++) {
            Reset-SaveTarget
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Save allocation failure $failure was not cleaned up: $($result.Text)"
            }
            Assert-NoSaveTemps
        }
        if ($failure -gt 160) { throw 'Save allocation sweep exceeded its limit' }
    } finally { Pop-Location }

    $faultProgram = @'
module app; import builtin.filesystem { saveText, FileError };
void main() {
    try { saveText("target.txt", "new"); print("ok"); }
    catch (FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
'@
    Build-SaveProbe $faultProgram
    Push-Location $dir
    try {
        foreach ($fault in @(
            @{ Name = 'open'; Output = "open`n5`nfalse`n0"; File = 'old' },
            @{ Name = 'save-platform'; Output = "platform`n120`nfalse`n0"; File = 'old' },
            @{ Name = 'save-collision'; Output = 'ok'; File = 'new' },
            @{ Name = 'save-collision-exhaust'; Output = "open`n80`nfalse`n0"; File = 'old' },
            @{ Name = 'type-close'; Output = "type`n5`ntrue`n6"; File = 'old' },
            @{ Name = 'info'; Output = "type`n5`nfalse`n0"; File = 'old' },
            @{ Name = 'write'; Output = "write`n5`nfalse`n0"; File = 'old' },
            @{ Name = 'write-close'; Output = "write`n5`ntrue`n6"; File = 'old' },
            @{ Name = 'zero-write'; Output = "write`n29`nfalse`n0"; File = 'old' },
            @{ Name = 'short-write'; Output = 'ok'; File = 'new' },
            @{ Name = 'save-rename'; Output = "rename`n5`nfalse`n0"; File = 'old' },
            @{ Name = 'save-rename-close'; Output = "rename`n5`ntrue`n6"; File = 'old' },
            @{ Name = 'close'; Output = "close`n6`ntrue`n6"; File = 'new' }
        )) {
            Reset-SaveTarget
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output) {
                throw "Save $($fault.Name) failure was incorrect: $($result.Text)"
            }
            Assert-SaveTarget $fault.File
            Assert-NoSaveTemps
        }
        $env:VO4_FS_FAULT = 'save-rename'
        for ($failure = 1; $failure -le 64; $failure++) {
            Reset-SaveTarget
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "rename`n5`nfalse`n0") { break }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Save error allocation failure $failure leaked: $($result.Text)"
            }
            Assert-SaveTarget 'old'
            Assert-NoSaveTemps
        }
        if ($failure -gt 64) { throw 'Save error allocation sweep exceeded its limit' }

        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Reset-SaveTarget
        $locked = [IO.File]::Open($target, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
        try {
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or !$result.Text.StartsWith("rename`n")) {
                throw "Save did not report the locked destination: $($result.Text)"
            }
        } finally { $locked.Dispose() }
        Assert-SaveTarget 'old'
        Assert-NoSaveTemps

        Reset-SaveTarget
        $env:VO4_FS_FAULT = 'save-rename-cleanup'
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or !$result.Text.Contains('VO4 save cleanup failed: 5; temporary file ') -or
            !$result.Text.Contains("rename`n5`nfalse`n0")) {
            throw "Save cleanup failure was not reported: $($result.Text)"
        }
        Assert-SaveTarget 'old'
        $temps = @(Get-SaveTemps)
        if ($temps.Count -ne 1) { throw "Expected one reported temporary file, got $($temps.Count)" }
        if (!$result.Text.Contains($temps[0].Name)) { throw 'Save cleanup diagnostic did not identify the temporary file' }
        Remove-Item -LiteralPath $temps[0].FullName -Force
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $defaultProgram = @'
module app; import builtin.filesystem;
void main() {
    try { filesystem.saveText("nested\\inside.txt", "default"); }
    catch (filesystem.FileError v_error) { print(v_error.v_operation); }
}
'@
    Build-SaveProbe $defaultProgram
    Push-Location $dir
    try {
        $env:VO4_FS_FAULT = 'save-rename'
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne 'rename' -or
            [IO.File]::ReadAllText((Join-Path $dir 'nested\inside.txt')) -cne 'nested') {
            throw "Nested save failure changed the destination: $($result.Text)"
        }
        Assert-NoSaveTemps
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne '') { throw "Default save import failed: $($result.Text)" }
        if ([IO.File]::ReadAllText((Join-Path $dir 'nested\inside.txt')) -cne 'default') {
            throw 'Default save import did not replace the nested file'
        }
        Assert-NoSaveTemps
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }
    foreach ($case in @(
        @{ Call = 'fs.saveText("target.txt", 1)'; Error = 'expected string' },
        @{ Call = 'fs.saveText(1, "text")'; Error = 'expected string' },
        @{ Call = 'fs.saveText("target.txt")'; Error = 'too few arguments' },
        @{ Call = 'fs.saveText("target.txt", "text", 1)'; Error = 'too many arguments' }
    )) {
        [IO.File]::WriteAllText($source, ('module app; import builtin.filesystem as fs; void main() { ' + $case.Call + '; }'))
        $result = Invoke-Captured $Compiler @('--emit-c', $source, (Join-Path $dir 'rejected.c'))
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Invalid save call was not rejected ($($case.Error)): $($result.Text)"
        }
    }
    Write-Output 'PASS filesystem staged text saves, failure handling, and cleanup'
} finally {
    $env:VO4_FS_FAULT = $priorFault
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
