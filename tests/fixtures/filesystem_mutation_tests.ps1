param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('filesystem-mutation-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$output = Join-Path $dir 'program.c'
$existing = Join-Path $dir 'existing.bin'
$created = Join-Path $dir 'created.bin'
$unicodeName = 'caf' + [char]0xE9 + '.bin'
$unicode = Join-Path $dir $unicodeName
$priorFault = $env:VO4_FS_FAULT
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $app -Force | Out-Null

function Reset-MutationFiles {
    [IO.File]::WriteAllText($existing, 'abcde', [Text.UTF8Encoding]::new($false))
    foreach ($path in @($created, $unicode)) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
}
function Build-MutationProbe($program) {
    $script:probe = Join-Path $dir ('probe-' + [guid]::NewGuid() + '.exe')
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem mutation emission failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem mutation probe build failed: $($result.Text)" }
}
function Assert-Existing($expected) {
    $actual = [IO.File]::ReadAllText($existing)
    if ($actual -cne $expected) { throw "Unexpected existing file contents: $actual; expected $expected" }
}

try {
    $program = @'
module app; import builtin.filesystem as fs;
exception Problem { int64 v_value; }
string pathArg() { print(11); return "existing.bin"; }
int64 lengthArg() { print(22); return 3; }
int64 failLength() { print(33); throw Problem(7); }
void main() {
    NativeBuffer s_read = new NativeBuffer(8);
    fs.createFile("created.bin");
    print(fs.readAt("created.bin", s_read, 0));
    try { fs.createFile("created.bin"); } catch (fs.FileError v_exists) { print(v_exists.v_operation); }
    try { fs.createFile("existing.bin"); } catch (fs.FileError v_existing) { print(v_existing.v_operation); }
    try { fs.createFile("missing-parent\\child.bin"); } catch (fs.FileError v_parent) { print(v_parent.v_operation); }
    fs.createFile("UNICODEFILE");
    print(fs.readAt("UNICODEFILE", s_read, 0));
    try { fs.truncateFile(pathArg(), failLength()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    fs.truncateFile(pathArg(), lengthArg());
    print(fs.readAt("existing.bin", s_read, 0));
    print(s_read[0]); print(s_read[1]); print(s_read[2]);
    fs.truncateFile("existing.bin", 5);
    print(fs.readAt("existing.bin", s_read, 0));
    print(s_read[0]); print(s_read[2]);
    try { fs.truncateFile("existing.bin", -1); }
    catch (fs.FileError v_negative) { print(v_negative.v_operation); print(v_negative.v_code == 87); }
    try { fs.truncateFile("missing.bin", 0); }
    catch (fs.FileError v_missing) { print(v_missing.v_operation); }
    try { fs.truncateFile(".", 0); }
    catch (fs.FileError v_directory) { print(v_directory.v_operation == "open" || v_directory.v_operation == "type"); }
    fs.truncateFile("existing.bin", 0);
    print(fs.readAt("existing.bin", s_read, 0));
}
'@
    $program = $program.Replace('UNICODEFILE', $unicodeName)
    $expected = "0`nopen`nopen`nopen`n0`n11`n33`n7`n11`n22`n3`n97`n98`n99`n5`n97`n99`nlength`ntrue`nopen`ntrue`n0"
    Build-MutationProbe $program
    Push-Location $dir
    try {
        Reset-MutationFiles
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Filesystem mutation probe failed: $($result.Text)"
        }
        if ((Get-Item -LiteralPath $existing).Length -ne 0 -or
            (Get-Item -LiteralPath $created).Length -ne 0 -or
            (Get-Item -LiteralPath $unicode).Length -ne 0) {
            throw 'Filesystem mutation produced unexpected file sizes'
        }
        for ($failure = 1; $failure -le 128; $failure++) {
            Reset-MutationFiles
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (object allocation|native buffer allocation|string allocation|exception storage) failed') {
                throw "Filesystem mutation allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 128) { throw 'Filesystem mutation allocation sweep exceeded its limit' }
    } finally { Pop-Location }

    $result = Invoke-Captured $Compiler @($source)
    if ($result.Status -ne 0) { throw "Filesystem mutation executable build failed: $($result.Text)" }
    Push-Location $dir
    try {
        Reset-MutationFiles
        $result = Invoke-Captured (Join-Path $app 'main.exe') @()
        if ($result.Status -ne 0 -or $result.Text -cne $expected) {
            throw "Filesystem mutation executable failed: $($result.Text)"
        }
    } finally { Pop-Location }

    $faultProgram = @'
module app; import builtin.filesystem as fs;
void main() {
    try { fs.truncateFile("existing.bin", 2); print("ok"); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
'@
    Build-MutationProbe $faultProgram
    $faults = @(
        @{ Name = 'open'; Output = "open`n5`nfalse`n0"; File = 'abcde' },
        @{ Name = 'type'; Output = "type`n5`nfalse`n0"; File = 'abcde' },
        @{ Name = 'type-close'; Output = "type`n5`ntrue`n6"; File = 'abcde' },
        @{ Name = 'nonseekable'; Output = "type`n50`nfalse`n0"; File = 'abcde' },
        @{ Name = 'info'; Output = "type`n5`nfalse`n0"; File = 'abcde' },
        @{ Name = 'seek'; Output = "seek`n5`nfalse`n0"; File = 'abcde' },
        @{ Name = 'truncate'; Output = "truncate`n5`nfalse`n0"; File = 'abcde' },
        @{ Name = 'truncate-close'; Output = "truncate`n5`ntrue`n6"; File = 'ab' },
        @{ Name = 'close'; Output = "close`n6`ntrue`n6"; File = 'ab' }
    )
    Push-Location $dir
    try {
        foreach ($fault in $faults) {
            Reset-MutationFiles
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output) {
                throw "Filesystem $($fault.Name) mutation failure was incorrect: $($result.Text)"
            }
            Assert-Existing $fault.File
        }
        $env:VO4_FS_FAULT = 'truncate-close'
        for ($failure = 1; $failure -le 64; $failure++) {
            Reset-MutationFiles
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq "truncate`n5`ntrue`n6") { break }
            if ($result.Status -ne 1 -or
                $result.Text -notmatch 'VO4 (string allocation|exception storage) failed') {
                throw "Filesystem mutation error allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 64) { throw 'Filesystem mutation error allocation sweep exceeded its limit' }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $createFault = @'
module app; import builtin.filesystem as fs;
void main() {
    try { fs.createFile("created.bin"); print("ok"); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
'@
    Build-MutationProbe $createFault
    Push-Location $dir
    try {
        foreach ($fault in @(
            @{ Name = 'open'; Output = "open`n5`nfalse`n0"; Created = $false },
            @{ Name = 'type'; Output = "type`n5`nfalse`n0"; Created = $true },
            @{ Name = 'type-close'; Output = "type`n5`ntrue`n6"; Created = $true },
            @{ Name = 'info'; Output = "type`n5`nfalse`n0"; Created = $true },
            @{ Name = 'close'; Output = "close`n6`ntrue`n6"; Created = $true }
        )) {
            Reset-MutationFiles
            $env:VO4_FS_FAULT = $fault.Name
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $fault.Output -or
                (Test-Path -LiteralPath $created) -ne $fault.Created) {
                throw "Filesystem $($fault.Name) creation failure was incorrect: $($result.Text)"
            }
            Assert-Existing 'abcde'
        }
    } finally {
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        Pop-Location
    }

    $package = Join-Path $dir 'package'
    $packageApp = Join-Path $package 'src\app'
    New-Item -ItemType Directory -Path $packageApp -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $package 'vo4.toml'), "[package]`nname = 'app'`nkind = 'application'`n")
    [IO.File]::WriteAllText((Join-Path $packageApp 'main.vo4'), @'
module app; import builtin.filesystem { createFile, truncateFile, FileError };
void main() {
    try { createFile("created.bin"); truncateFile("created.bin", 2); print("ok"); }
    catch (FileError v_error) { print(v_error.v_operation); }
}
'@)
    Push-Location $package
    try { $result = Invoke-Captured $Compiler @('build') } finally { Pop-Location }
    if ($result.Status -ne 0) { throw "Filesystem mutation package build failed: $($result.Text)" }
    Push-Location $dir
    try {
        Reset-MutationFiles
        $result = Invoke-Captured (Join-Path $package 'build\app.exe') @()
        if ($result.Status -ne 0 -or $result.Text -cne 'ok' -or
            (Get-Item -LiteralPath $created).Length -ne 2) {
            throw "Filesystem mutation package failed: $($result.Text)"
        }
    } finally { Pop-Location }

    $rejections = @(
        @{ Call = 'fs.createFile()'; Error = 'too few arguments' },
        @{ Call = 'fs.createFile(1)'; Error = 'expected string' },
        @{ Call = 'fs.createFile("x", "y")'; Error = 'too many arguments' },
        @{ Call = 'fs.truncateFile("x")'; Error = 'too few arguments' },
        @{ Call = 'fs.truncateFile("x", "bad")'; Error = 'expected int64' },
        @{ Call = 'fs.truncateFile("x", 1, 2)'; Error = 'too many arguments' },
        @{ Call = 'print(fs.createFile("x"))'; Error = 'void' },
        @{ Call = 'print(fs.truncateFile("x", 0))'; Error = 'void' }
    )
    foreach ($case in $rejections) {
        $bad = 'module app; import builtin.filesystem as fs; void main() { ' + $case.Call + '; }'
        [IO.File]::WriteAllText($source, $bad)
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
            throw "Filesystem invalid mutation was not rejected ($($case.Error)): $($result.Text)"
        }
    }
    Write-Output 'PASS filesystem creation, truncation, failures, and cleanup'
} finally {
    $env:VO4_FS_FAULT = $priorFault
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
