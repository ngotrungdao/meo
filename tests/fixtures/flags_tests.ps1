param([Parameter(Mandatory=$true)][string]$Compiler)

$dir = Join-Path (Get-Location) ('flags-tests-' + [guid]::NewGuid())
$source = Join-Path $dir 'main.vo4'
$output = Join-Path $dir 'program.c'
New-Item -ItemType Directory -Path $dir | Out-Null
try {
    $cases = @(
        @{ Source = 'flags F : int32 { A } void main() {}'; Error = 'unsigned backing type' },
        @{ Source = 'flags F {} void main() {}'; Error = 'cannot be empty' },
        @{ Source = 'flags F { A = -1 } void main() {}'; Error = 'cannot be negative' },
        @{ Source = 'flags F { A = 0 } void main() {}'; Error = 'nonzero powers of two' },
        @{ Source = 'flags F { A = 3 } void main() {}'; Error = 'nonzero powers of two' },
        @{ Source = 'flags F { A = 1, B = 1 } void main() {}'; Error = 'duplicate enum value' },
        @{ Source = 'flags F : uint8 { A = 128, B } void main() {}'; Error = 'overflows its backing type' },
        @{ Source = 'flags F : uint8 { A = 256 } void main() {}'; Error = 'does not fit its backing type' },
        @{ Source = 'flags F { none } void main() {}'; Error = 'conflicts with a built-in member' },
        @{ Source = 'flags F { all } void main() {}'; Error = 'conflicts with a built-in member' },
        @{ Source = 'flags F { A } flags G { A } void main() { F v_x = F.A | G.A; }'; Error = 'expected F, got G' },
        @{ Source = 'flags F { A } void main() { F v_x = F.A | 1; }'; Error = 'expected F, got int64' },
        @{ Source = 'void main() { print(1 | 2); }'; Error = 'requires flags operands' },
        @{ Source = 'void main() { print(~1); }'; Error = 'requires flags operands' },
        @{ Source = 'flags F { A } void main() { F v_x = F.A + F.A; }'; Error = 'arithmetic requires numeric operands' },
        @{ Source = 'flags F { A } void main() { F v_x = 1; }'; Error = 'expected F, got int64' },
        @{ Source = 'flags F { A } void main() { print(F.A.has()); }'; Error = 'expects one positional flags argument' },
        @{ Source = 'flags F { A } flags G { A } void main() { print(F.A.has(G.A)); }'; Error = 'expected F, got G' },
        @{ Source = 'flags F { A } void main() { F? v_x; print(~v_x); }'; Error = 'expected non-null F' },
        @{ Source = 'flags F { A } void main() { print(F.A.name()); }'; Error = 'flags values do not support name()' },
        @{ Source = 'flags F { A, B } void main() { F v_x = F.A; switch (v_x) { case F.A: print(1); case F.B: print(2); } }'; Error = 'flags switch requires a default arm' }
    )
    foreach ($case in $cases) {
        [IO.File]::WriteAllText($source, $case.Source)
        [IO.File]::WriteAllText($output, 'preserved')
        $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error) -or
            [IO.File]::ReadAllText($output) -cne 'preserved') {
            throw "Expected flags rejection '$($case.Error)': $($result.Text)"
        }
    }

    [IO.File]::WriteAllText($source, 'flags F : uint64 { High = 9223372036854775808 } void main() { print(F.High.toInt64()); }')
    $result = Invoke-Captured $Compiler @($source)
    if ($result.Status -ne 0) { throw "Wide flags fixture failed to compile: $($result.Text)" }
    $result = Invoke-Captured (Join-Path $dir 'main.exe') @()
    if ($result.Status -ne 1 -or !$result.Text.Contains('does not fit int64')) {
        throw "Wide flags conversion was not rejected: $($result.Text)"
    }

    $app = Join-Path $dir 'app'
    $library = Join-Path $dir 'permissions'
    New-Item -ItemType Directory -Path $app, $library | Out-Null
    [IO.File]::WriteAllText((Join-Path $library 'main.vo4'),
        'module permissions; public flags Access { Read, Write }')
    [IO.File]::WriteAllText((Join-Path $app 'main.vo4'),
        'module app; import permissions { Access }; void main() { Access v_x = Access.Read | Access.Write; print(v_x == Access.all); }')
    $result = Invoke-Captured $Compiler @((Join-Path $app 'main.vo4'))
    if ($result.Status -ne 0) { throw "Imported flags failed to compile: $($result.Text)" }
    $result = Invoke-Captured (Join-Path $app 'main.exe') @()
    if ($result.Status -ne 0 -or $result.Text -cne 'true') {
        throw "Imported flags failed: $($result.Text)"
    }
    Write-Output "PASS flags rejection and wide conversion ($($cases.Count) cases)"
} finally {
    if (Test-Path -LiteralPath $dir) { Remove-Item -LiteralPath $dir -Recurse -Force }
}
