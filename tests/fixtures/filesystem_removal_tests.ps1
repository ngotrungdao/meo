param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$dir = Join-Path (Get-Location) ('filesystem-removal-tests-' + [guid]::NewGuid())
$app = Join-Path $dir 'app'
$source = Join-Path $app 'main.vo4'
$output = Join-Path $dir 'program.c'
$previousFault = $env:VO4_FS_FAULT
Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Path $app | Out-Null

function Build-RemovalProbe($program) {
    $script:probe = Join-Path $dir ('probe-' + [guid]::NewGuid() + '.exe')
    [IO.File]::WriteAllText($source, $program, [Text.UTF8Encoding]::new($false))
    $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
    if ($result.Status -ne 0) { throw "Removal emission failed: $($result.Text)" }
    $result = Invoke-Captured $Tcc @('-DVO4_RUNTIME_VALIDATE', '-I', $dir, '-o', $probe,
                                    (Join-Path $PSScriptRoot 'filesystem_probe.c'))
    if ($result.Status -ne 0) { throw "Removal probe build failed: $($result.Text)" }
}
function Reset-RemovalFiles {
    $test = Join-Path $dir 'test'
    if (Test-Path -LiteralPath $test) { Remove-Item -LiteralPath $test -Recurse -Force }
    New-Item -ItemType Directory -Path $test | Out-Null
    [IO.File]::WriteAllText((Join-Path $test 'source.txt'), 'source')
    [IO.File]::WriteAllText((Join-Path $test 'existing.txt'), 'keep')
}

try {
    $program = @'
module app; import builtin.filesystem as fs;
void main() {
    try { fs.rename("test\\source.txt", "test\\existing.txt"); }
    catch (fs.FileError v_exists) { print(v_exists.v_operation); }
    print(fs.info("test\\source.txt").v_exists);
    NativeBuffer s_bytes = new NativeBuffer(4);
    fs.readAt("test\\existing.txt", s_bytes, 0);
    print(s_bytes[0] == 107);
    try { fs.removeDirectory("test"); }
    catch (fs.FileError v_nonempty) { print(v_nonempty.v_operation); }
    fs.rename("test\\source.txt", "test\\moved.txt");
    print(fs.info("test\\moved.txt").v_exists);
    fs.removeFile("test\\moved.txt");
    fs.removeFile("test\\existing.txt");
    fs.removeDirectory("test");
    print(fs.info("test").v_exists);
    try { fs.removeFile("test\\missing.txt"); }
    catch (fs.FileError v_missing) { print(v_missing.v_operation); }
}
'@
    Build-RemovalProbe $program
    $expected = "rename`ntrue`ntrue`nrmdir`ntrue`nfalse`nremove"
    Push-Location $dir
    try {
        for ($failure = 0; $failure -le 512; $failure++) {
            Reset-RemovalFiles
            [array]$probeArguments = if ($failure) { "$failure" } else { @() }
            $result = Invoke-Captured $probe $probeArguments
            if ($result.Status -eq 0) {
                if ($result.Text -cne $expected) { throw "Unexpected removal output: $($result.Text)" }
                if ($failure) { break }
            } elseif ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 .*(allocation|storage).*failed') {
                throw "Removal allocation failure $failure was not cleaned up: $($result.Text)"
            }
        }
        if ($failure -gt 512) { throw "Removal allocation sweep exceeded its limit: $($result.Text)" }
    } finally { Pop-Location }

    $faultProgram = @'
module app; import builtin.filesystem as fs;
void main() {
    try { fs.removeFile("test\\source.txt"); }
    catch (fs.FileError v_remove) { print(v_remove.v_operation); print(v_remove.v_code); }
    try { fs.removeDirectory("test"); }
    catch (fs.FileError v_directory) { print(v_directory.v_operation); print(v_directory.v_code); }
    try { fs.rename("test\\existing.txt", "test\\new.txt"); }
    catch (fs.FileError v_rename) { print(v_rename.v_operation); print(v_rename.v_code); }
}
'@
    Build-RemovalProbe $faultProgram
    Push-Location $dir
    try {
        foreach ($case in @(
            @{ Fault = 'remove'; Output = "remove`n5`nrmdir`n145" },
            @{ Fault = 'rmdir'; Output = "rmdir`n5" },
            @{ Fault = 'rename'; Output = "rmdir`n145`nrename`n5" }
        )) {
            Reset-RemovalFiles
            $env:VO4_FS_FAULT = $case.Fault
            $result = Invoke-Captured $probe @()
            if ($result.Status -ne 0 -or $result.Text -cne $case.Output) {
                throw "Removal fault $($case.Fault) failed: $($result.Text)"
            }
        }
    } finally { Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue; Pop-Location }

    $unicode = 'caf' + [char]0xE9 + '.txt'
    $unicodeProgram = @'
module app; import builtin.filesystem { createFile, rename, removeFile, info };
void main() {
    createFile("UNICODE");
    rename("UNICODE", "moved.txt");
    print(info("moved.txt").v_exists);
    removeFile("moved.txt");
}
'@
    Build-RemovalProbe ($unicodeProgram.Replace('UNICODE', $unicode))
    Push-Location $dir
    try {
        $result = Invoke-Captured $probe @()
        if ($result.Status -ne 0 -or $result.Text -cne 'true') {
            throw "Unicode rename failed: $($result.Text)"
        }
    } finally { Pop-Location }
    Write-Output 'PASS filesystem removal, rename, and cleanup'
} finally {
    $env:VO4_FS_FAULT = $previousFault
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
