param([Parameter(Mandatory=$true)][string]$Compiler)

$unavailable = 'external functions require at least one --c-header'
$declaration = 'extern "C" int64 add(int64 v_a, int64 v_b);'
$cases = @(
    @{ Name = 'valid'; Source = 'extern "C" void notify(); extern "C" float32 f32(float32 v_x); extern "C" float64 f64(float64 v_x); ' + $declaration + ' void main() { unsafe { notify(); print(f32(1.0)); print(f64(1.0)); print(add(1, 2)); } }'; Error = $unavailable },
    @{ Name = 'unused'; Source = $declaration + ' void main() {}'; Error = $unavailable },
    @{ Name = 'outside'; Source = $declaration + ' void main() { print(add(1, 2)); }'; Error = "call to external function 'add' requires an unsafe block" },
    @{ Name = 'after_block'; Source = $declaration + ' void main() { unsafe {} print(add(1, 2)); }'; Error = "call to external function 'add' requires an unsafe block" },
    @{ Name = 'closure'; Source = $declaration + ' alias Reader = int64 Function(); void main() { unsafe { Reader s_reader = () { return add(1, 2); }; } }'; Error = "call to external function 'add' requires an unsafe block" },
    @{ Name = 'closure_explicit'; Source = $declaration + ' alias Reader = int64 Function(); void main() { Reader s_reader = () { unsafe { return add(1, 2); } }; }'; Error = $unavailable },
    @{ Name = 'finally_outside'; Source = $declaration + ' void main() { try { unsafe { return; } } finally { print(add(1, 2)); } }'; Error = "call to external function 'add' requires an unsafe block" },
    @{ Name = 'finally_inside'; Source = $declaration + ' void main() { unsafe { try { return; } finally { print(add(1, 2)); } } }'; Error = $unavailable },
    @{ Name = 'interpolation'; Source = $declaration + ' void main() { unsafe { print(`${add(1, 2)}`); } }'; Error = $unavailable },
    @{ Name = 'generic_inside'; Source = $declaration + ' T test<T : value>(T v_x) { unsafe { print(add(1, 2)); } return v_x; } void main() { print(test(1)); }'; Error = $unavailable },
    @{ Name = 'generic_outside'; Source = $declaration + ' T test<T : value>(T v_x) { print(add(1, 2)); return v_x; } void main() { unsafe { print(test(1)); } }'; Error = "call to external function 'add' requires an unsafe block" },
    @{ Name = 'static_initializer'; Source = $declaration + ' class Registry { static int64 v_value = add(1, 2); } void main() {}'; Error = "call to external function 'add' requires an unsafe block" },
    @{ Name = 'wrong_type'; Source = $declaration + ' void main() { unsafe { print(add("bad", 2)); } }'; Error = 'expected int64, got string' },
    @{ Name = 'abi_wrong_type'; Source = 'extern "C" c_int native(c_size_t v_n); void main() { unsafe { print(native("bad")); } }'; Error = 'expected int64, got string' },
    @{ Name = 'abi_unsafe'; Source = 'extern "C" c_int native(c_size_t v_n); void main() { print(native(1)); }'; Error = "call to external function 'native' requires an unsafe block" },
    @{ Name = 'abi_local'; Source = 'void main() { c_int v_n; }'; Error = 'expected an identifier' },
    @{ Name = 'abi_result'; Source = 'c_size_t value() { return 1; } void main() {}'; Error = 'expected an identifier' },
    @{ Name = 'wrong_count'; Source = $declaration + ' void main() { unsafe { print(add(1)); } }'; Error = "too few arguments to 'add'" },
    @{ Name = 'named'; Source = $declaration + ' void main() { unsafe { print(add(v_a: 1, v_b: 2)); } }'; Error = "does not accept named arguments" },
    @{ Name = 'optional_call'; Source = $declaration + ' void main() { unsafe { print(add?.(1, 2)); } }'; Error = "must be called directly" },
    @{ Name = 'division'; Source = $declaration + ' void main() { int64 v_a = 4; unsafe { print(add(v_a: 2, 1)); } }'; Error = $unavailable },
    @{ Name = 'callable'; Source = $declaration + ' alias Binary = int64 Function(int64, int64); void main() { Binary v_f = add; }'; Error = "cannot be used as a callable value" },
    @{ Name = 'result_type'; Source = 'extern "C" bool test(); void main() {}'; Error = 'external result type must be' },
    @{ Name = 'argument_type'; Source = 'extern "C" void test(string v_text); void main() {}'; Error = 'external parameter type must be' },
    @{ Name = 'void_argument'; Source = 'extern "C" void test(void v_x); void main() {}'; Error = 'external parameter type must be' },
    @{ Name = 'unicode'; Source = 'extern "C" void café(); void main() {}'; Error = 'must be a portable C identifier' },
    @{ Name = 'c_keyword'; Source = 'extern "C" void typedef(); void main() {}'; Error = 'must be a portable C identifier' },
    @{ Name = 'public'; Source = 'public extern "C" void test(); void main() {}'; Error = 'external functions are private to their module' },
    @{ Name = 'language'; Source = 'extern "C++" void test(); void main() {}'; Error = 'expected' },
    @{ Name = 'duplicate_parameter'; Source = 'extern "C" int64 test(int64 v_x, int64 v_x); void main() {}'; Error = "duplicate parameter 'v_x'" },
    @{ Name = 'overload'; Source = $declaration + ' int64 add(int64 v_x) { return v_x; } void main() {}'; Error = "cannot be overloaded or redeclared" },
    @{ Name = 'generic_overload'; Source = $declaration + ' T add<T : value>(T v_x) { return v_x; } void main() {}'; Error = "cannot be overloaded" },
    @{ Name = 'entry'; Source = 'extern "C" void main();'; Error = "entry point 'main' cannot be external" },
    @{ Name = 'redeclared'; Source = $declaration + ' ' + $declaration + ' void main() {}'; Error = "cannot be overloaded or redeclared" }
)

$dir = Join-Path (Get-Location) 'external-tests'
New-Item -ItemType Directory -Path $dir | Out-Null
try {
    foreach ($case in $cases) {
        $source = Join-Path $dir ($case.Name + '.vo4')
        $output = Join-Path $dir ($case.Name + '.c')
        try {
            [IO.File]::WriteAllText($source, $case.Source, [Text.UTF8Encoding]::new($false))
            [IO.File]::WriteAllText($output, 'preserve')
            $result = Invoke-Captured $Compiler @('--emit-c', $source, $output)
            if ($result.Status -eq 0 -or !$result.Text.Contains($case.Error)) {
                throw "External test '$($case.Name)' expected '$($case.Error)': $($result.Text)"
            }
            if ([IO.File]::ReadAllText($output) -cne 'preserve') {
                throw "External test '$($case.Name)' modified the output on failure"
            }
        } finally {
            if (Test-Path -LiteralPath $source) { Remove-Item -LiteralPath $source }
            if (Test-Path -LiteralPath $output) { Remove-Item -LiteralPath $output }
        }
    }
    $appDir = Join-Path $dir 'app'
    $aDir = Join-Path $dir 'a'
    $bDir = Join-Path $dir 'b'
    $app = Join-Path $appDir 'main.vo4'
    $a = Join-Path $aDir 'main.vo4'
    $b = Join-Path $bDir 'main.vo4'
    $output = Join-Path $dir 'modules.c'
    try {
        New-Item -ItemType Directory -Path $appDir, $aDir, $bDir | Out-Null
        [IO.File]::WriteAllText($app, 'module app; import a; import b; void main() {}')
        [IO.File]::WriteAllText($a, 'module a; extern "C" int64 native(int64 v_x);')
        [IO.File]::WriteAllText($b, 'module b; extern "C" int64 native(int64 v_y);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains($unavailable)) {
            throw "Matching external declarations should reach the validation gate: $($result.Text)"
        }
        [IO.File]::WriteAllText($b, 'module b; extern "C" float64 native(int64 v_x);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting external declarations were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($a, 'module a; extern "C" int64 native(cstring v_text);')
        [IO.File]::WriteAllText($b, 'module b; extern "C" int64 native(NativePtr v_pointer);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting native pointer and C-string declarations were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($a, 'module a; extern "C" int64 native(nativebuffer v_buffer);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting native buffer and pointer declarations were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($b, 'module b; extern "C" int64 native(const nativebuffer v_buffer);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting const and mutable buffer declarations were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($a, 'module a; extern "C" c_int native(c_size_t v_value);')
        [IO.File]::WriteAllText($b, 'module b; extern "C" int64 native(c_size_t v_value);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting native integer results were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($b, 'module b; extern "C" c_int native(int64 v_value);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting native integer parameters were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($a, 'module a; extern "C" int64 native(nativeresource v_value);')
        [IO.File]::WriteAllText($b, 'module b; extern "C" int64 native(NativePtr v_value);')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("conflicting external declarations for 'native'")) {
            throw "Conflicting native resource and pointer parameters were not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($a, 'module a; extern "C" int64 native(int64 v_x);')
        [IO.File]::WriteAllText($app, 'module app; import a; void main() { unsafe { print(a.native(1)); } }')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("'a.native' is private")) {
            throw "Cross-module external call was not rejected: $($result.Text)"
        }
        [IO.File]::WriteAllText($app, 'module app; import a { native }; void main() {}')
        $result = Invoke-Captured $Compiler @('--emit-c', $app, $output)
        if ($result.Status -eq 0 -or !$result.Text.Contains("'a.native' is private")) {
            throw "External function import was not rejected: $($result.Text)"
        }
    } finally {
        foreach ($path in @($app, $a, $b, $output)) {
            if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
        }
        foreach ($path in @($appDir, $aDir, $bDir)) {
            if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
        }
    }
} finally {
    Remove-Item -LiteralPath $dir
}
Write-Output "PASS external declarations and unsafe calls ($($cases.Count) cases and module checks)"
