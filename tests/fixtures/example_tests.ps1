param([Parameter(Mandatory=$true)][string]$Compiler, [Parameter(Mandatory=$true)][string]$Tcc)

$samples = Join-Path (Split-Path -Parent (Split-Path -Parent $PSScriptRoot)) 'examples'
$dir = Join-Path (Get-Location) 'example-tests'

function Copy-Sample($relative) {
    $target = Join-Path $dir $relative
    $parent = Split-Path -Parent $target
    New-Item -ItemType Directory -Force -Path $parent | Out-Null
    Copy-Item -LiteralPath (Join-Path $samples $relative) -Destination $target
}
function Require-Command($path, $arguments) {
    $result = Invoke-Captured $path $arguments
    if ($result.Status -ne 0) { throw "Example command failed ($path): $($result.Text)" }
}
function Require-Output($path, $expected) {
    $result = Invoke-Captured $path @()
    if ($result.Status -ne 0 -or $result.Text -cne $expected) {
        throw "Example returned unexpected output ($path): $($result.Text)"
    }
}
function Reset-ExampleOutput($path) {
    if ($path -and (Test-Path -LiteralPath $path)) { Remove-Item -LiteralPath $path -Force }
}
function Test-SourceExample($name, $expected, $nativeArguments, $archive, $trackNative, $handledFailures, $sweep, $module, $resetFile) {
    $folder = Join-Path $dir $name
    $sourceFolder = if ($module) { Join-Path $folder $module } else { $folder }
    $source = Join-Path $sourceFolder 'main.vo4'
    $exe = Join-Path $sourceFolder 'main.exe'
    $generated = Join-Path $folder 'program.c'
    $probe = Join-Path $folder 'allocation.exe'
    $resetPath = if ($resetFile) { Join-Path $folder $resetFile } else { $null }
    Require-Command $Compiler ($nativeArguments + @($source))
    Reset-ExampleOutput $resetPath
    Require-Output $exe $expected
    Require-Command $Compiler (@('--emit-c') + $nativeArguments + @($source, $generated))
    $probeSource = if ($module -and !$trackNative) { 'filesystem_probe.c' } else { 'allocation_probe.c' }
    $arguments = @('-DVO4_RUNTIME_VALIDATE', '-I', $folder, '-o', $probe,
                   (Join-Path $PSScriptRoot $probeSource))
    if ($trackNative) { $arguments += '-DVO4_EXAMPLE_NATIVE_PROBE' }
    elseif ($archive) { $arguments += $archive }
    Require-Command $Tcc $arguments
    Reset-ExampleOutput $resetPath
    Require-Output $probe $expected
    if ($trackNative -or $sweep) {
        $seenHandled = @{}
        for ($failure = 1; $failure -le 128; $failure++) {
            Reset-ExampleOutput $resetPath
            $result = Invoke-Captured $probe @("$failure")
            if ($result.Status -eq 0 -and $result.Text -ceq $expected) { break }
            if ($result.Status -eq 0 -and $result.Text -cin $handledFailures) {
                $seenHandled[$result.Text] = $true
                continue
            }
            if ($result.Status -ne 1 -or $result.Text -notmatch 'VO4 (object allocation|string allocation|native buffer allocation|exception storage|weak handle acquisition|embedded object allocation|embedded list allocation|map allocation|set allocation) failed') {
                throw "Example allocation failure $failure was not cleaned up ($name): $($result.Text)"
            }
        }
        if ($failure -gt 128) { throw "Example allocation failure sweep exceeded its limit ($name)" }
        foreach ($handled in $handledFailures) {
            if (!$seenHandled.ContainsKey($handled)) {
                throw "Example native allocation failure was not exercised ($name): $handled"
            }
        }
        Write-Output "PASS $name ($($failure - 1) allocation failures)"
    }
}

New-Item -ItemType Directory -Path $dir | Out-Null
try {
    $files = @(
        '49_exceptions\main.vo4',
        '50_enums_and_switch\main.vo4',
        '51_static_members\main.vo4',
        '52_callbacks\main.vo4',
        '53_local_packages\app\vo4.toml',
        '53_local_packages\app\src\demo\main.vo4',
        '53_local_packages\mathlib\vo4.toml',
        '53_local_packages\mathlib\src\mathlib\main.vo4',
        '54_native_interop\main.vo4',
        '54_native_interop\api.h',
        '54_native_interop\api.c',
        '55_native_package\app\vo4.toml',
        '55_native_package\app\src\nativeapp\main.vo4',
        '55_native_package\native_math\vo4.toml',
        '55_native_package\native_math\src\native_math\main.vo4',
        '55_native_package\native_math\native\api.h',
        '55_native_package\native_math\native\api.c',
        '56_sensor_report\main.vo4',
        '56_sensor_report\api.h',
        '56_sensor_report\api.c',
        '57_native_utf8\main.vo4',
        '57_native_utf8\api.h',
        '57_native_utf8\api.c',
        '58_native_resource_lifetime\main.vo4',
        '58_native_resource_lifetime\api.h',
        '58_native_resource_lifetime\api.c',
        '59_inventory_report\main.vo4',
        '60_order_invoice\main.vo4',
        '61_filesystem_read\reader\main.vo4',
        '61_filesystem_read\message.txt',
        '62_filesystem_errors\errors\main.vo4',
        '63_owned_native_string\native_demo\main.vo4',
        '63_owned_native_string\api.h',
        '63_owned_native_string\api.c',
        '64_flags\main.vo4',
        '65_filesystem_create\create\main.vo4',
        '66_filesystem_directory\demo\main.vo4',
        '67_filesystem_cleanup\demo\main.vo4',
        '68_nested_patterns\main.vo4',
        '69_generic_methods\main.vo4',
        '70_generic_type_methods\main.vo4',
        '71_generic_interfaces\main.vo4',
        '72_generic_inheritance\main.vo4',
        '73_abstract_generic_classes\main.vo4',
        '74_generic_constraints\main.vo4',
        '75_generic_named_constraints\main.vo4',
        '76_multiple_constraints\main.vo4',
        '77_hashable_constraint\main.vo4',
        '81_numeric_conversion\main.vo4',
        '82_conversion_matrix\main.vo4',
        '83_object_casts\main.vo4',
        '91_static_collections\main.vo4',
        '92_nullable_collections\main.vo4',
        '84_filesystem_text\demo\main.vo4',
        '84_filesystem_text\message.txt',
        '85_filesystem_write_text\demo\main.vo4',
        '86_binary_files\demo\main.vo4',
        '87_filesystem_save_text\demo\main.vo4'
    )
    foreach ($file in $files) { Copy-Sample $file }

    Test-SourceExample '49_exceptions' "42`nInvalid quantity:`n-1`nFinished" @() $null
    Test-SourceExample '50_enums_and_switch' "Working`n2`nPending`nRunning`nDone`nUnknown status" @() $null
    Test-SourceExample '51_static_members' "42`n42`n2" @() $null
    Test-SourceExample '52_callbacks' "42`n21`nOrder: tea`nOrder: tea ready`nMenu: coffee`nMenu: tea`nunavailable`ntrue" @() $null $false @() $true
    Test-SourceExample '64_flags' "true`nfalse`n4`ntrue" @() $null $false @() $true
    Test-SourceExample '68_nested_patterns' "order-42`nHanoi" @() $null $false @() $true
    Test-SourceExample '69_generic_methods' "Item: tea`nQuantity: 3`nPaid: true" @() $null $false @() $true
    Test-SourceExample '70_generic_type_methods' "tea: 3`nProduct 42, quantity 3" @() $null $false @() $true
    Test-SourceExample '71_generic_interfaces' "3 units`n3 boxes`nProduct: tea" @() $null $false @() $true
    Test-SourceExample '72_generic_inheritance' "Store: tea`nShelf: coffee" @() $null $false @() $true
    Test-SourceExample '73_abstract_generic_classes' "tea: in stock`ncoffee: reorder" @() $null $false @() $true
    Test-SourceExample '74_generic_constraints' "8`n14`n4" @() $null $false @() $true
    Test-SourceExample '75_generic_named_constraints' "tea`nProduct: tea" @() $null $false @() $true
    Test-SourceExample '76_multiple_constraints' '42: tea' @() $null $false @() $true
    Test-SourceExample '77_hashable_constraint' "true`ntrue" @() $null $false @() $true
    Test-SourceExample '81_numeric_conversion' "42`n23`nOut of range" @() $null $false @() $true
    Test-SourceExample '82_conversion_matrix' "42`n42`n42`n1.5`n2`ntrue`nInvalid number`nCaught conversion error`ntrue" @() $null $false @() $true
    Test-SourceExample '83_object_casts' "Smart local: Rex`nSmart parameter: Rex`nExplicit cast: Rex`nInterface: Rex`ntrue`nInvalid cast`nAfter removal: expired`nRetested: cat`nCat: not a dog" @() $null $false @() $true
    Test-SourceExample '91_static_collections' "tea: 12`ntrue`ncoffee: true`nCounts: 1, 1`nRemoved observation: true" @() $null $false @() $true
    Test-SourceExample '92_nullable_collections' "Static null key: true`nStatic null element: true`nLocal null key: 12`nLocal null element: true`nOptional address absent: true`nOptional address: Hanoi" @() $null $false @() $true
    Test-SourceExample '59_inventory_report' "Stock:`ntea`n3`ncoffee`n5`nReorder:`ntea`nRejected delivery:`n-1" @() $null $false @() $true
    Test-SourceExample '60_order_invoice' "tea`n500`ncoffee`n375`nSubtotal in cents:`n875`nTotal in cents:`n1000`nInvalid order line:`ninvalid" @() $null $false @() $true

    $previousFault = $env:VO4_FS_FAULT
    Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
    try {
        Push-Location (Join-Path $dir '67_filesystem_cleanup')
        try {
            Test-SourceExample '67_filesystem_cleanup' "true`nfalse" @() $null $false @() $false 'demo'
        } finally { Pop-Location }
        Push-Location (Join-Path $dir '66_filesystem_directory')
        try {
            Test-SourceExample '66_filesystem_directory' "true`ntrue" @() $null $false @() $true 'demo'
        } finally { Pop-Location }
        Push-Location (Join-Path $dir '61_filesystem_read')
        try {
            Test-SourceExample '61_filesystem_read' "4`n86`n33`ntrue`n0" @() $null $false @() $true 'reader'
        } finally { Pop-Location }
        Push-Location (Join-Path $dir '84_filesystem_text')
        try {
            Test-SourceExample '84_filesystem_text' "Hello, Vo4!`ntrue`nlimit" @() $null $false @() $true 'demo'
        } finally { Pop-Location }
        Push-Location (Join-Path $dir '85_filesystem_write_text')
        try {
            Test-SourceExample '85_filesystem_write_text' 'Hello, Vo4!' @() $null $false @() $true 'demo'
            if ([IO.File]::ReadAllText((Join-Path (Get-Location) 'vo4-write-text-example.txt')) -cne 'Hello, Vo4!') {
                throw 'Text write example produced incorrect file contents'
            }
        } finally { Pop-Location }
        Push-Location (Join-Path $dir '87_filesystem_save_text')
        try {
            Test-SourceExample '87_filesystem_save_text' 'Saved safely' @() $null $false @() $true 'demo'
            if ([IO.File]::ReadAllText((Join-Path (Get-Location) 'vo4-save-text-example.txt')) -cne 'Saved safely') {
                throw 'Text save example produced incorrect file contents'
            }
        } finally { Pop-Location }
        $binaryFolder = Join-Path $dir '86_binary_files'
        $binaryOutput = Join-Path $binaryFolder 'vo4-binary-example.bin'
        Push-Location $binaryFolder
        try {
            Test-SourceExample '86_binary_files' "4`n4`n0`n255`n65`n128" @() $null $false @() $true 'demo' 'vo4-binary-example.bin'
            $bytes = [IO.File]::ReadAllBytes($binaryOutput)
            if ([Convert]::ToBase64String($bytes) -cne [Convert]::ToBase64String([byte[]]@(0, 255, 65, 128))) {
                throw 'Binary example produced incorrect file contents'
            }
            $probe = Join-Path $binaryFolder 'allocation.exe'
            foreach ($case in @(
                @{ Fault = 'short-write'; Output = "3`nShort write" },
                @{ Fault = 'zero-write'; Output = "0`nShort write" },
                @{ Fault = 'short-read'; Output = "4`n1`n0`nShort read" }
            )) {
                Reset-ExampleOutput $binaryOutput
                $env:VO4_FS_FAULT = $case.Fault
                $result = Invoke-Captured $probe @()
                if ($result.Status -ne 0 -or $result.Text -cne $case.Output) {
                    throw "Binary example $($case.Fault) handling failed: $($result.Text)"
                }
            }
            Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
            [IO.File]::WriteAllBytes($binaryOutput, [byte[]]@(7))
            $result = Invoke-Captured $probe @()
            $bytes = [IO.File]::ReadAllBytes($binaryOutput)
            if ($result.Status -ne 0 -or $result.Text -cne "open`n80" -or $bytes.Length -ne 1 -or $bytes[0] -ne 7) {
                throw "Binary example did not protect an existing file: $($result.Text)"
            }
        } finally {
            Remove-Item Env:\VO4_FS_FAULT -ErrorAction SilentlyContinue
            Pop-Location
        }
        Push-Location (Join-Path $dir '62_filesystem_errors')
        try {
            Test-SourceExample '62_filesystem_errors' "0`nopen`nfalse`noffset`ntype" @() $null $false @() $true 'errors'
        } finally { Pop-Location }
        $createFolder = Join-Path $dir '65_filesystem_create'
        $createSource = Join-Path $createFolder 'create\main.vo4'
        Require-Command $Compiler @($createSource)
        Push-Location $createFolder
        try {
            Require-Output (Join-Path $createFolder 'create\main.exe') "3`n1`n86"
            $createdFile = Join-Path $createFolder 'vo4-new-example.bin'
            if ([IO.File]::ReadAllText($createdFile) -cne 'V') {
                throw 'Filesystem creation example did not truncate the file'
            }
        } finally { Pop-Location }
    } finally { $env:VO4_FS_FAULT = $previousFault }

    $folder = Join-Path $dir '54_native_interop'
    $object = Join-Path $folder 'api.o'
    $archive = Join-Path $folder 'api.a'
    Require-Command $Tcc @('-c', '-o', $object, (Join-Path $folder 'api.c'))
    Require-Command $Tcc @('-ar', 'rcs', $archive, $object)
    Test-SourceExample '54_native_interop' "5`n6`ntrue`n9`n2`n42`n7`n0`nfalse`n0" `
        @('--c-header', (Join-Path $folder 'api.h'), '--native-lib', $archive) $archive

    $nativeExamples = @(
        @{ Name = '56_sensor_report'; Output = "Readings:`n3`nSum:`n69`nhigh`n3`n0";
           Handled = @("Unable to open sensor`n0") },
        @{ Name = '57_native_utf8'; Output = "5`n662`n99`n169`n3`n298"; Handled = @() },
        @{ Name = '58_native_resource_lifetime'; Output = "false`n7`n1`n8`n2`n1`n0`n2";
           Handled = @("false`nUnable to open handle`n0`n0", "false`n7`n1`nUnable to open handle`n0`n1") }
    )
    foreach ($example in $nativeExamples) {
        $folder = Join-Path $dir $example.Name
        $object = Join-Path $folder 'api.o'
        $archive = Join-Path $folder 'api.a'
        Require-Command $Tcc @('-c', '-o', $object, (Join-Path $folder 'api.c'))
        Require-Command $Tcc @('-ar', 'rcs', $archive, $object)
        Test-SourceExample $example.Name $example.Output `
            @('--c-header', (Join-Path $folder 'api.h'), '--native-lib', $archive) `
            $archive $true $example.Handled
    }

    $folder = Join-Path $dir '63_owned_native_string'
    $object = Join-Path $folder 'api.o'
    $archive = Join-Path $folder 'api.a'
    Require-Command $Tcc @('-c', '-o', $object, (Join-Path $folder 'api.c'))
    Require-Command $Tcc @('-ar', 'rcs', $archive, $object)
    Test-SourceExample '63_owned_native_string' "unterminated`n3`ntrue`nfalse`ntrue`n0" `
        @('--c-header', (Join-Path $folder 'api.h'), '--native-lib', $archive) `
        $archive $true @('Native allocation failed') $false 'native_demo'

    $app = Join-Path $dir '53_local_packages\app'
    Push-Location $app
    try { Require-Command $Compiler @('build') } finally { Pop-Location }
    Require-Output (Join-Path $app 'build\demo.exe') '42'

    $native = Join-Path $dir '55_native_package\native_math\native'
    $object = Join-Path $native 'api.o'
    $archive = Join-Path $native 'api.a'
    Require-Command $Tcc @('-c', '-o', $object, (Join-Path $native 'api.c'))
    Require-Command $Tcc @('-ar', 'rcs', $archive, $object)
    $app = Join-Path $dir '55_native_package\app'
    Push-Location $app
    try { Require-Command $Compiler @('build') } finally { Pop-Location }
    Require-Output (Join-Path $app 'build\nativeapp.exe') '42'
    Write-Output 'PASS examples 49-77, 81-87, and 91-92'
} finally {
    Remove-Item -LiteralPath $dir -Recurse -Force
}
