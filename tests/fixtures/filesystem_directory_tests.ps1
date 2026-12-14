param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('filesystem-directory-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$output = Join-Path $dir 'program.c'
$contents = Join-Path $dir 'contents'
$priorFault = $env:VO4_FS_FAULT
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $app, $contents, (Join-Path $dir 'empty') -Force | Out-Null
[IO.File]::WriteAllText((Join-Path $dir 'existing.bin'), 'abc')
[IO.File]::WriteAllText((Join-Path $contents 'alpha.txt'), 'a')
[IO.File]::WriteAllText((Join-Path $contents 'beta.txt'), 'b')

function Build-DirectoryProbe($program) {
    $script:probe = Join-Path $dir ('probe-' + [guid]::NewGuid() + '.exe')
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Filesystem directory emission failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Filesystem directory probe build failed: $($result.Text)" }
}
function Assert-Probe($expected, $arguments = @()) {
    $result = Invoke-Captured $probe $arguments
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "Filesystem directory probe failed (expected $expected): $($result.Text)"
    }
}

try {
    Build-DirectoryProbe ([IO.File]::ReadAllText((Join-Path $PSScriptRoot 'filesystem_metadata.vo4')))
    Push-Location $dir
    try { Assert-Probe "true`ntrue`ntrue`n3`ntrue`ntrue`n-1`ntrue`ntrue`n-1" }
    finally { Pop-Location }

    $program = @'
module app; import builtin.filesystem as fs;
void main() {
    List<string> s_names = new List<string>();
    s_names.add("old");
    try { fs.listDirectory("contents", s_names, 2, 17); print("ok"); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
    print(s_names.count()); print(s_names.contains("old"));
    print(s_names.contains("alpha.txt")); print(s_names.contains("beta.txt"));
}
'@
    Build-DirectoryProbe $program
    Push-Location $dir
    try {
        Assert-Probe "ok`n2`nfalse`ntrue`ntrue"
        foreach ($fault in @(
            @{ Name = 'list-open'; Output = "list`n5`nfalse`n0" },
            @{ Name = 'list-next'; Output = "list`n5`nfalse`n0" },
            @{ Name = 'list-next-close'; Output = "list`n5`ntrue`n6" },
            @{ Name = 'list-close'; Output = "close`n6`ntrue`n6" },
            @{ Name = 'encoding'; Output = "encoding`n1113`nfalse`n0" },
            @{ Name = 'encoding-close'; Output = "encoding`n1113`ntrue`n6" }
        )) {
            $env:VO4_FS_FAULT = $fault.Name
            Assert-Probe ($fault.Output + "`n1`ntrue`nfalse`nfalse")
        }
        Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
        foreach ($fault in @('', 'list-next-close')) {
            if ($fault) { $env:VO4_FS_FAULT = $fault }
            else { Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue }
            for ($failure = 1; $failure -le 128; $failure++) {
                $result = Invoke-Captured $probe @("$failure")
                if ($result.Status -eq 0) {
                    $expected = if ($fault) { "list`n5`ntrue`n6`n1`ntrue`nfalse`nfalse" } else { "ok`n2`nfalse`ntrue`ntrue" }
                    if ($result.Text -cne $expected) { throw "Unexpected directory sweep output: $($result.Text)" }
                    break
                }
                if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 .*(allocation|storage).*failed') {
                    throw "Directory allocation failure $failure was not cleaned up: $($result.Text)"
                }
            }
            if ($failure -gt 128) { throw 'Directory allocation sweep exceeded its limit' }
        }
    } finally { Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue; Pop-Location }

    $limits = @'
module app; import builtin.filesystem as fs;
void main() {
    List<string> s_names = new List<string>();
    s_names.add("old");
    try { fs.listDirectory("contents", s_names, 1, 100); }
    catch (fs.FileError v_count) { print(v_count.v_operation); }
    print(s_names.count()); print(s_names.contains("old"));
    try { fs.listDirectory("contents", s_names, 2, 16); }
    catch (fs.FileError v_bytes) { print(v_bytes.v_operation); }
    print(s_names.contains("old"));
    try { fs.listDirectory("contents", s_names, -1, 10); }
    catch (fs.FileError v_negative) { print(v_negative.v_operation); }
    fs.listDirectory("empty", s_names, 0, 0);
    print(s_names.count());
    try { fs.createDirectory("existing.bin"); }
    catch (fs.FileError v_file) { print(v_file.v_operation); }
    try { fs.createDirectory("missing-parent\\child"); }
    catch (fs.FileError v_parent) { print(v_parent.v_operation); }
    fs.createDirectory("newdir");
    try { fs.createDirectory("newdir"); }
    catch (fs.FileError v_exists) { print(v_exists.v_operation); }
    print(fs.info("newdir").v_kind == fs.PathKind.Directory);
}
'@
    Build-DirectoryProbe $limits
    Push-Location $dir
    try { Assert-Probe "limit`n1`ntrue`nlimit`ntrue`nlength`n0`nmkdir`nmkdir`nmkdir`ntrue" }
    finally { Pop-Location }

    $iteration = @'
module app; import builtin.filesystem as fs;
void main() {
    List<string> s_names = new List<string>();
    s_names.add("old");
    for (string v_name in s_names) {
        fs.listDirectory("empty", s_names, 0, 0);
    }
}
'@
    Build-DirectoryProbe $iteration
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 1 -or $result.Text -cne 'VO4 cannot structurally modify a list during iteration') {
            throw "Directory iteration mutation was not rejected: $($result.Text)"
        }
    } finally { Pop-Location }

    $argumentOrder = @'
module app; import builtin.filesystem as fs;
exception Problem { int64 v_value; }
string pathArg() { print(1); return "contents"; }
int64 entriesArg() { print(2); return 2; }
int64 failBytes() { print(3); throw Problem(4); }
void main() {
    List<string> s_names = new List<string>();
    s_names.add("old");
    try { fs.listDirectory(pathArg(), s_names, entriesArg(), failBytes()); }
    catch (Problem v_problem) { print(v_problem.v_value); }
    print(s_names.contains("old"));
}
'@
    Build-DirectoryProbe $argumentOrder
    Push-Location $dir
    try { Assert-Probe "1`n2`n3`n4`ntrue" } finally { Pop-Location }

    $metadataFault = @'
module app; import builtin.filesystem as fs;
void main() {
    try { fs.FileInfo v_info = fs.info("existing.bin"); print(v_info.v_kind == fs.PathKind.Other); }
    catch (fs.FileError v_error) {
        print(v_error.v_operation); print(v_error.v_code);
        print(v_error.v_closeFailed); print(v_error.v_closeCode);
    }
}
'@
    Build-DirectoryProbe $metadataFault
    Push-Location $dir
    try {
        foreach ($fault in @(
            @{ Name = 'open'; Output = "open`n5`nfalse`n0" },
            @{ Name = 'type'; Output = "type`n5`nfalse`n0" },
            @{ Name = 'type-close'; Output = "type`n5`ntrue`n6" },
            @{ Name = 'info'; Output = "metadata`n5`nfalse`n0" },
            @{ Name = 'oversize'; Output = "metadata`n534`nfalse`n0" },
            @{ Name = 'nonseekable'; Output = 'true' },
            @{ Name = 'close'; Output = "close`n6`ntrue`n6" }
        )) {
            $env:VO4_FS_FAULT = $fault.Name
            Assert-Probe $fault.Output
        }
    } finally { Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue; Pop-Location }

    $unicodeName = 'caf' + [char]0xE9
    [IO.File]::WriteAllText((Join-Path $dir $unicodeName), 'x')
    $unicodeProgram = @'
module app; import builtin.filesystem { info, listDirectory, FileInfo, PathKind, FileError };
void main() {
    FileInfo v_info = info("UNICODE");
    print(v_info.v_kind == PathKind.File); print(v_info.v_size);
    List<string> s_names = new List<string>();
    listDirectory(".", s_names, 100, 10000);
    print(s_names.contains("UNICODE"));
}
'@
    $unicodeProgram = $unicodeProgram.Replace('UNICODE', $unicodeName)
    Build-DirectoryProbe $unicodeProgram
    Push-Location $dir
    try { Assert-Probe "true`n1`ntrue" } finally { Pop-Location }

    $badCalls = @(
        'fs.listDirectory("contents", 1, 2, 20)',
        'fs.listDirectory("contents", s_numbers, 2, 20)',
        'fs.listDirectory("contents", s_names, -1, "bad")',
        'fs.info(1)',
        'fs.createDirectory()'
    )
    foreach ($call in $badCalls) {
        $bad = 'module app; import builtin.filesystem as fs; void main() { List<string> s_names = new List<string>(); List<int64> s_numbers = new List<int64>(); ' + $call + '; }'
        [IO.File]::WriteAllText($source, $bad)
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0) { throw "Invalid filesystem call was accepted: $call" }
    }

    $package = Join-Path $dir 'package'
    $packageApp = Join-Path $package 'src\app'
    New-Item -ItemType Directory -Path $packageApp -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $package 'vo4.toml'), "[package]`nname = 'app'`nkind = 'application'`n")
    [IO.File]::WriteAllText((Join-Path $packageApp 'main.vo4'), @'
module app; import builtin.filesystem { info, listDirectory, PathKind };
void main() {
    List<string> s_names = new List<string>();
    listDirectory("contents", s_names, 2, 17);
    print(s_names.count()); print(info("contents").v_kind == PathKind.Directory);
}
'@)
    Push-Location $package
    try { $result = Invoke-Captured $Compiler @('build') } finally { Pop-Location }
    if ($result.Status -ne 0) { throw "Filesystem directory package build failed: $($result.Text)" }
    Push-Location $dir
    try {
        $result = Invoke-Captured (Join-Path $package 'build\app.exe') @()
        if ($result.Status -ne 0 -or $result.Text -cne "2`ntrue") {
            throw "Filesystem directory package failed: $($result.Text)"
        }
    } finally { Pop-Location }
    Write-Output 'PASS filesystem metadata, directories, failures, and cleanup'
} finally {
    $env:VO4_FS_FAULT = $priorFault
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
