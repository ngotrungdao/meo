# Run in Windows PowerShell on a clean Windows x64 machine with the release ZIP.
# Supply the SHA-256 from the independently verified artifact record.
param(
    [Parameter(Mandatory=$true)][string]$Archive,
    [Parameter(Mandatory=$true)][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$Sha256
)
$ErrorActionPreference = 'Stop'
$zip = (Resolve-Path -LiteralPath $Archive).Path
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $zip).Hash -ne $Sha256) {
    throw 'Archive SHA-256 mismatch'
}
if (-not [Environment]::Is64BitProcess -or $env:PROCESSOR_ARCHITECTURE -ne 'AMD64') {
    throw 'Run on Windows x64 in a 64-bit PowerShell process'
}
$parent = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$root = Join-Path $parent ('Meo offline ' + [Guid]::NewGuid().ToString('N'))
$install = Join-Path $root 'fresh install'
$meo = Join-Path $install 'meo.exe'

function Invoke-OfflineProbe([string]$Directory, [string]$Program, [string]$Arguments,
                             [string]$Rejection, [string]$Expected) {
    $p = New-Object System.Diagnostics.Process
    try {
        $info = $p.StartInfo
        $info.FileName = $Program
        $info.Arguments = $Arguments
        $info.WorkingDirectory = $Directory
        $info.UseShellExecute = $false
        $info.CreateNoWindow = $true
        $info.RedirectStandardOutput = $true
        $info.RedirectStandardError = $true
        $info.EnvironmentVariables.Clear()
        foreach ($key in 'SystemRoot','WINDIR','ComSpec','PATHEXT','PROCESSOR_ARCHITECTURE') {
            $info.EnvironmentVariables[$key] = [Environment]::GetEnvironmentVariable($key)
        }
        $info.EnvironmentVariables['PATH'] = Join-Path $env:SystemRoot 'System32'
        foreach ($key in 'TEMP','TMP','USERPROFILE','LOCALAPPDATA','APPDATA') {
            $info.EnvironmentVariables[$key] = $root
        }
        if (-not $p.Start()) { throw "Cannot start $Program" }
        $out = $p.StandardOutput.ReadToEndAsync()
        $err = $p.StandardError.ReadToEndAsync()
        $p.WaitForExit()
        $message = $err.Result
        if (($message + $out.Result) -match 'ALARM|MEO child cleanup:') { throw ($message + $out.Result) }
        if ($Rejection) {
            if ($p.ExitCode -eq 0 -or $message -notmatch $Rejection) {
                throw "Expected $Rejection from $Arguments. Got $message"
            }
        } elseif ($p.ExitCode -ne 0) {
            throw "$Program $Arguments failed ($($p.ExitCode)) $message $($out.Result)"
        }
        if ($Expected -and $out.Result.Trim() -cne $Expected) {
            throw "Unexpected output from $Arguments. Got $($out.Result)"
        }
    } finally {
        $p.Dispose()
    }
}

New-Item -ItemType Directory -Path $root | Out-Null
try {
    New-Item -ItemType Directory -Path $install | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xf $zip -C $install
    if ($LASTEXITCODE) { throw 'Archive extraction failed' }
    Invoke-OfflineProbe $root $meo 'doctor'
    Invoke-OfflineProbe $root $meo 'create cli fresh'
    $project = Join-Path $root 'fresh'
    Invoke-OfflineProbe $project $meo 'check'
    Invoke-OfflineProbe $project $meo 'build'
    Invoke-OfflineProbe $project $meo 'run -- "two words"' '' 'Hello, two words!'
    Invoke-OfflineProbe $project $meo 'build --debug'
    Invoke-OfflineProbe $project $meo 'debug --adapter-path' '' (Join-Path $install 'llvm\bin\lldb-dap.exe')
    $exe = Join-Path $project 'build\fresh.exe'
    $files = @($exe, (Join-Path $project 'build\debug\fresh.exe'), (Join-Path $project 'build\debug\fresh.meodbg.json'))
    $before = (Get-FileHash -LiteralPath $files).Hash -join ''
    [IO.File]::WriteAllLines((Join-Path $project 'src\fresh\main.meo'),
                             [string[]]@('module fresh;', 'void main() { missing(); }'))
    foreach ($arg in 'check','build','build --debug') {
        Invoke-OfflineProbe $project $meo $arg '(?s)main\.meo:2.*missing'
        if (((Get-FileHash -LiteralPath $files).Hash -join '') -ne $before) {
            throw "Previous output changed after $arg"
        }
    }
    Invoke-OfflineProbe $project $exe 'restored' '' 'Hello, restored!'
} finally {
    $actual = Get-Item -LiteralPath $root -Force
    if ($actual.FullName -ne $root -or $actual.Parent.FullName -ne $parent.TrimEnd('\') -or
        ($actual.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'Unexpected temporary path during cleanup'
    }
    Remove-Item -LiteralPath $root -Recurse -Force
}
Write-Output "PASS offline Windows x64 $([Environment]::OSVersion.Version), archive $Sha256, CLI, debugger selection, rollback and cleanup"
