[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Generator,
    [Parameter(Mandatory)][string]$Metadata,
    [Parameter(Mandatory)][string]$VcTools,
    [Parameter(Mandatory)][string]$Output,
    [string]$LlvmTools,
    [string]$Diagnostics
)

$ErrorActionPreference = 'Stop'
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$generatorScript = Join-Path $PSScriptRoot '..\..\cppwin32\New-ImportLibraries.ps1'
$probe = Join-Path $PSScriptRoot 'imports-c99.c'
$librarian = Join-Path $VcTools 'lib.exe'
$compiler = Join-Path $VcTools 'cl.exe'
$stubCompiler = $compiler
$linker = Join-Path $VcTools 'link.exe'
if ($LlvmTools) {
    $compiler = Join-Path $LlvmTools 'clang.exe'
    $stubCompiler = Join-Path $LlvmTools 'clang-cl.exe'
    $linker = Join-Path $LlvmTools 'lld-link.exe'
}

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Tool exited with code $LASTEXITCODE"
    }
}

function Get-PeImports([string]$File) {
    $listing = Invoke-Tool (Join-Path $VcTools 'dumpbin.exe') @('/nologo', '/imports', $File)
    if ($Diagnostics) {
        $name = "$(Split-Path -Leaf $File)-imports.txt"
        $listing | Set-Content -LiteralPath (Join-Path $Diagnostics $name)
    }
    $listing
}

function Test-Probe([string]$Name, [string]$Imports, [string]$Definition, [string[]]$ExpectedImports) {
    $obj = Join-Path $outputPath "$Name.obj"
    $exe = Join-Path $outputPath "$Name.exe"
    if ($LlvmTools) {
        $args = @('--target=x86_64-pc-windows-msvc', '-std=c99', '-pedantic-errors', '-Wall', '-Wextra',
            '-Werror', '-Wstrict-prototypes', '-fshort-enums', '-O2', '-c', '-I', $Imports, '-o', $obj, $probe)
        if ($Definition) { $args += "-D$Definition" }
    } else {
        $args = @('/nologo', '/TC', '/std:c11', '/W4', '/WX', '/O2', '/Zl', '/c', "/I$Imports", "/Fo$obj", $probe)
        if ($Definition) { $args += "/D$Definition" }
    }
    Invoke-Tool $compiler $args
    $libraries = @(Get-ChildItem -LiteralPath $Imports -Filter '*.lib' -File | Select-Object -ExpandProperty FullName)
    Invoke-Tool $linker (@('/nologo', '/machine:x64', '/nodefaultlib', '/entry:probe_entry',
        '/subsystem:console', '/wx', "/out:$exe", $obj) + $libraries)
    Invoke-Tool $exe @()

    $actual = Get-PeImports $exe
    $entries = @(foreach ($line in $actual) {
        if ($line -match '^\s+(\S+\.dll)\s*$') {
            $dll = $Matches[1]
        } elseif ($line -match '^\s+[0-9A-Fa-f]+\s+([A-Za-z_][A-Za-z_0-9]*)\s*$') {
            "$dll!$($Matches[1])"
        }
    })
    if ($actual -match 'delay load imports' -or
        @(Compare-Object $entries $ExpectedImports -CaseSensitive).Count -ne 0) {
        throw "Unexpected PE imports for ${Name}:`n$($actual -join "`n")"
    }
    Write-Output "Built and ran $Name; PE imports: $($entries -join ', ')."
}

$eager = Join-Path $outputPath 'eager'
$optional = Join-Path $outputPath 'optional'
$runtimeImports = @('kernel32.dll!FreeLibrary', 'kernel32.dll!GetLastError', 'kernel32.dll!GetProcAddress',
    'kernel32.dll!LoadLibraryExW', 'kernel32.dll!SetLastError')
$selectedImports = @{
    Generator = $Generator
    Metadata = $Metadata
    Exports = "$PSScriptRoot\exports.txt"
    C99 = $true
}
& $generatorScript @selectedImports -Output $eager -DirectCoff -Librarian 'unused-librarian.exe'
Test-Probe 'eager' $eager '' @('kernel32.dll!CloseHandle', 'kernel32.dll!CreateFile2',
    'kernel32.dll!ExitProcess', 'user32.dll!GetDpiForSystem')

& $generatorScript @selectedImports -Output $optional -Delay "$PSScriptRoot\delay.txt" `
    -Compiler $stubCompiler -Librarian $librarian -DirectCoff
Test-Probe 'optional' $optional 'CPPWIN32_OPTIONAL' ($runtimeImports + @(
    'kernel32.dll!CloseHandle', 'kernel32.dll!ExitProcess'))

$findExports = Join-Path $outputPath 'find-exports.txt'
Set-Content -LiteralPath $findExports -Value 'Windows.Win32.Storage.FileSystem.FindFirstFile*',
    'Windows.Win32.Storage.FileSystem.FindFirstFileW', 'Windows.Win32.Storage.FileSystem.FindClose',
    'Windows.Win32.Storage.FileSystem.CreateFileW', 'Windows.Win32.System.Com.CoInitializeEx',
    'Windows.Win32.Globalization.GetStringTypeW',
    'Windows.Win32.System.Environment.GetEnvironmentVariableA',
    'Windows.Win32.UI.Input.KeyboardAndMouse.GetKeyboardState',
    'Windows.Win32.System.Threading.ExitProcess'
$findRecursive = Join-Path $outputPath 'find-recursive'
$findOpaque = Join-Path $outputPath 'find-opaque'
$findSelection = @{ Generator = $Generator; Metadata = $Metadata; Exports = $findExports; C99 = $true; DirectCoff = $true }
& $generatorScript @findSelection -Output $findRecursive -TypeClosure
& $generatorScript @findSelection -Output $findOpaque
$findHeader = Get-Content -LiteralPath "$findRecursive\win32\imports.h" -Raw
$opaqueHeader = Get-Content -LiteralPath "$findOpaque\win32\imports.h" -Raw
$variants = @([regex]::Matches($findHeader, '\b__stdcall (FindFirstFile\w*)\(') | ForEach-Object { $_.Groups[1].Value })
$expectedVariants = @('FindFirstFileA', 'FindFirstFileW', 'FindFirstFileExA', 'FindFirstFileExW',
    'FindFirstFileExFromAppW', 'FindFirstFileNameW', 'FindFirstFileNameTransactedW',
    'FindFirstFileTransactedA', 'FindFirstFileTransactedW')
if ($variants.Count -ne $expectedVariants.Count -or
    @(Compare-Object $variants $expectedVariants -CaseSensitive).Count -ne 0 -or
    $findHeader -cnotmatch '#include <wchar\.h>' -or
    $findHeader -cnotmatch 'FindFirstFileA\(const char\* lpFileName, WIN32_FIND_DATAA\* lpFindFileData\);' -or
    $findHeader -cnotmatch 'FindFirstFileW\(const wchar_t\* lpFileName, WIN32_FIND_DATAW\* lpFindFileData\);' -or
    $findHeader -cnotmatch 'FindFirstFileNameW\([^;]*, wchar_t\* LinkName\);' -or
    $findHeader -cnotmatch 'FindFirstFileExW\([^,]*, FINDEX_INFO_LEVELS fInfoLevelId, void\* lpFindFileData, FINDEX_SEARCH_OPS fSearchOp, void\* lpSearchFilter, FIND_FIRST_EX_FLAGS dwAdditionalFlags\);' -or
    $findHeader -cnotmatch 'FindFirstFileExFromAppW\([^;]*, uint32_t dwAdditionalFlags\);' -or
    $findHeader -cnotmatch 'CoInitializeEx\([^,]*, uint32_t dwCoInit\);' -or
    $findHeader -cnotmatch 'GetStringTypeW\([^,]*, const wchar_t\* lpSrcStr, int32_t cchSrc, uint16_t\* lpCharType\);' -or
    $findHeader -cnotmatch 'GetEnvironmentVariableA\(const char\* lpName, char\* lpBuffer, uint32_t nSize\);' -or
    $findHeader -cnotmatch 'GetKeyboardState\(uint8_t\* lpKeyState\);' -or
    $findHeader -cnotmatch 'wchar_t cFileName\[260\];\s+wchar_t cAlternateFileName\[14\];' -or
    $findHeader -cnotmatch '(?m)^    char cFileName\[260\];\s+char cAlternateFileName\[14\];' -or
    $opaqueHeader -cnotmatch 'typedef struct WIN32_FIND_DATAW WIN32_FIND_DATAW;' -or
    $opaqueHeader -cmatch 'struct WIN32_FIND_DATAW\s*\{' -or $opaqueHeader -cmatch '\bFILETIME\b' -or
    $opaqueHeader -cnotmatch 'FindFirstFileExW\([^,]*, int32_t fInfoLevelId, void\* lpFindFileData, int32_t fSearchOp,' -or
    $opaqueHeader -cmatch '\b(?:FINDEX_INFO_LEVELS|FINDEX_SEARCH_OPS|FIND_FIRST_EX_FLAGS|FindExInfoBasic|FIND_FIRST_EX_LARGE_FETCH)\b' -or
    "$findHeader`n$opaqueHeader" -cmatch '\b(?:WIN32_FIND_DATA[AW]|FILETIME)_t\b') {
    throw 'Unexpected wildcard matches, text or numeric types, parameter names, or structure declarations.'
}
Test-Probe 'find-recursive' $findRecursive 'CPPWIN32_RECURSIVE' @(
    'kernel32.dll!FindFirstFileA', 'kernel32.dll!FindFirstFileW', 'kernel32.dll!FindFirstFileExW', 'kernel32.dll!FindClose',
    'kernel32.dll!GetStringTypeW', 'kernel32.dll!ExitProcess')

$findDelay = Join-Path $outputPath 'find-delay.txt'
$findOptional = Join-Path $outputPath 'find-optional'
Set-Content -LiteralPath $findDelay -Value 'Windows.Win32.Storage.FileSystem.FindFirstFileExW'
& $generatorScript @findSelection -Output $findOptional -TypeClosure -Delay $findDelay `
    -Compiler $stubCompiler -Librarian $librarian
Test-Probe 'find-optional' $findOptional 'CPPWIN32_RECURSIVE' ($runtimeImports + @(
    'kernel32.dll!FindFirstFileA', 'kernel32.dll!FindFirstFileW', 'kernel32.dll!FindClose',
    'kernel32.dll!GetStringTypeW', 'kernel32.dll!ExitProcess'))

$nextExports = Join-Path $outputPath 'next-exports.txt'
Set-Content -LiteralPath $nextExports -Value 'Windows.Win32.Storage.FileSystem.FindNextFileW'
$nextSelection = @{ Generator = $Generator; Metadata = $Metadata; Exports = $nextExports; C99 = $true; DirectCoff = $true }
$nextOpaque = Join-Path $outputPath 'next-opaque'
$nextRecursive = Join-Path $outputPath 'next-recursive'
& $generatorScript @nextSelection -Output $nextOpaque
& $generatorScript @nextSelection -Output $nextRecursive -TypeClosure
if ((Get-Content -LiteralPath "$nextOpaque\win32\imports.h" -Raw) -cmatch '#include <wchar\.h>' -or
    (Get-Content -LiteralPath "$nextRecursive\win32\imports.h" -Raw) -cnotmatch '#include <wchar\.h>') {
    throw 'Expected wchar.h only when the wide structure fields are emitted.'
}

if (!$LlvmTools) {
    $nativeExe = Join-Path $outputPath 'native-delay.exe'
    $nativeObj = Join-Path $outputPath 'native-delay.obj'
    Invoke-Tool $compiler @('/nologo', '/TC', '/std:c11', '/O2', '/W4', '/WX', '/DCPPWIN32_NATIVE_DELAY',
        "/I$eager", "/Fo$nativeObj", $probe, '/link', '/machine:x64', '/wx', '/nodefaultlib:user32.lib',
        '/delayload:user32.dll', "/out:$nativeExe", "$eager\user32.dll.lib", 'delayimp.lib')
    Invoke-Tool $nativeExe @()
    $actual = (Get-PeImports $nativeExe) -join "`n"
    if ($actual -notmatch '(?m)^\s*Section contains the following delay load imports:\s*\n\s+user32\.dll\s*$' -or
        $actual -notmatch '(?m)^\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+GetDpiForSystem\s*$' -or
        [regex]::Matches($actual, '(?im)^\s+user32\.dll\s*$').Count -ne 1) {
        throw "Unexpected native delay PE imports:`n$actual"
    }
    Write-Output 'Verified the native delay helper patches the generated user32.dll import slot.'
}

$fixture = Join-Path $outputPath 'fixture'
$fixtureMetadata = Join-Path $outputPath 'fixture.dll'
$fixtureExports = Join-Path $outputPath 'fixture-exports.txt'
$fixtureDelay = Join-Path $outputPath 'fixture-delay.txt'
Add-Type -Path "$PSScriptRoot\fixture.cs" -OutputAssembly $fixtureMetadata -CompilerOptions '/unsafe'
$exports = Get-Content -LiteralPath "$PSScriptRoot\fixture-exports.txt"
$exports -replace '^Fixture\.WakeByAddressSingle$', 'Fixture.WakeAddress' |
    Set-Content -LiteralPath $fixtureExports
Add-Content -LiteralPath $fixtureExports -Value 'Fixture.Widths', 'Fixture.Yield'
Get-Content -LiteralPath "$PSScriptRoot\fixture-delay.txt" | Set-Content -LiteralPath $fixtureDelay
Add-Content -LiteralPath $fixtureDelay -Value 'Fixture.Yield'
# Exercise the librarian path with the same C projection switch.
& $generatorScript -Generator $Generator -Metadata $fixtureMetadata -Exports $fixtureExports `
    -Output $fixture -Delay $fixtureDelay -Compiler $stubCompiler -Librarian $librarian -C99
Test-Probe 'fixture' $fixture 'CPPWIN32_FIXTURE' ($runtimeImports + @('kernel32.dll!ExitProcess',
    'kernel32.dll!GetCurrentProcessId', 'api-ms-win-core-synch-l1-2-0.dll!WakeByAddressSingle'))
$fixtureHeader = Get-Content -LiteralPath "$fixture\win32\imports.h" -Raw
if ($fixtureHeader -cmatch '#include <wchar\.h>' -or
    $fixtureHeader -cnotmatch '\buint16_t u16\b[^;]*\bintptr_t iptr, uintptr_t uptr\);' -or
    $fixtureHeader -cnotmatch 'Scale\(int32_t cppwin32_arg1, int32_t cppwin32_arg2, int32_t denominator\);') {
    throw 'Expected a narrow-only header with numeric uint16_t, metadata names, and deterministic name fallbacks.'
}

$packedExports = Join-Path $outputPath 'packed-exports.txt'
$packed = Join-Path $outputPath 'packed'
Set-Content -LiteralPath $packedExports -Value 'Fixture.PackedPointer', 'Fixture.ExitProcess'
& $generatorScript -Generator $Generator -Metadata $fixtureMetadata -Exports $packedExports -Output $packed `
    -C99 -TypeClosure -DirectCoff
Test-Probe 'packed' $packed 'CPPWIN32_PACKED' @('kernel32.dll!ExitProcess')

function Test-Rejection([string]$Name, [string[]]$Exports, [string]$Expected, [string[]]$Extra = @(),
    [string]$InputMetadata = $fixtureMetadata) {
    $list = Join-Path $outputPath "$Name.txt"
    $destination = Join-Path $outputPath $Name
    Set-Content -LiteralPath $list -Value $Exports
    $result = & $Generator -input $InputMetadata -imports $list -output $destination -c99 @Extra 2>&1
    if ($LASTEXITCODE -eq 0 -or ($result -join "`n") -notmatch $Expected -or (Test-Path -LiteralPath $destination)) {
        throw "Expected $Name to be rejected before creating output: $result"
    }
}

Test-Rejection 'duplicate-name' @('Fixture.ProcessId', 'OtherFixture.ProcessId') 'C99 name collision: ProcessId'
Test-Rejection 'duplicate-entry' @('Fixture.ProcessId', 'OtherFixture.GetCurrentProcessId') `
    'C99 name collision: GetCurrentProcessId'
Test-Rejection 'duplicate-type' @('Fixture.Opaque', 'OtherFixture.OtherOpaque') 'C99 opaque type collision: Frame\b'
Test-Rejection 'duplicate-enum-member' @('Fixture.Widths') 'C99 name collision: Zero\b' @('-type-closure')
Test-Rejection 'type-function-collision' @('Fixture.Opaque', 'OtherFixture.Frame') 'C99 name collision: Frame\b'
Test-Rejection 'reserved-type' @('Fixture.ReservedPointer') 'Reserved or invalid C99 identifier: struct\b'
$scaleDelay = Join-Path $outputPath 'scale-delay.txt'
Set-Content -LiteralPath $scaleDelay -Value 'Fixture.Scale'
Test-Rejection 'duplicate-probe' @('Fixture.Scale', 'OtherFixture.IsScalePresent') `
    'C99 name collision: IsScalePresent' @('-delay', $scaleDelay)
Test-Rejection 'by-value-struct' @('Fixture.ByValue') 'Unsupported import type: Fixture.Frame'
Test-Rejection 'explicit-layout' @('Fixture.ExplicitPointer') 'Unsupported C99 structure layout: Fixture.Overlaid' `
    @('-type-closure')
Test-Rejection 'unmatched-wildcard' @('Windows.Win32.Storage.FileSystem.FindFirstFileNoSuch*') `
    'No public named P/Invoke for x64: Windows\.Win32\.Storage\.FileSystem\.FindFirstFileNoSuch\*' @() $Metadata

$result = & $Generator -c99 2>&1
if ($LASTEXITCODE -eq 0 -or ($result -join "`n") -notmatch '-c99 requires -imports') {
    throw "Expected -c99 without -imports to be rejected: $result"
}
$result = & $Generator -type-closure 2>&1
if ($LASTEXITCODE -eq 0 -or ($result -join "`n") -notmatch '-type-closure requires -imports') {
    throw "Expected -type-closure without -imports to be rejected: $result"
}
Write-Output 'Verified C99 name collisions, unsupported signatures and layouts, and unmatched export selectors.'
