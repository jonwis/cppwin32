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
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
New-Item -ItemType Directory -Path $out | Out-Null
$generatorScript = Join-Path $PSScriptRoot '..\..\cppwin32\New-ImportLibraries.ps1'
$librarian = Join-Path $VcTools 'lib.exe'
$compiler = Join-Path $VcTools 'cl.exe'
$linker = Join-Path $VcTools 'link.exe'
$compileArgs = @('/nologo', '/c', '/std:c++17', '/O2', '/Gy', '/Zl', '/X', '/W4', '/WX')
if ($LlvmTools) {
    $compiler = Join-Path $LlvmTools 'clang-cl.exe'
    $linker = Join-Path $LlvmTools 'lld-link.exe'
    $compileArgs += '--target=x86_64-pc-windows-msvc'
}

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Tool exited with code $LASTEXITCODE" }
}

function Test-Probe([string]$Name, [string]$Definition, [string[]]$Expected) {
    $includes = Join-Path $out $Name
    $obj = Join-Path $out "$Name.obj"
    $exe = Join-Path $out "$Name.exe"
    $args = $compileArgs + @("/I$includes", "/Fo$obj", "$PSScriptRoot\imports-type-closure.cpp")
    if ($Definition) { $args += "/D$Definition" }
    Invoke-Tool $compiler $args
    $libraries = @(Get-ChildItem -LiteralPath $includes -Filter '*.lib' -File | Select-Object -ExpandProperty FullName)
    Invoke-Tool $linker (@('/nologo', '/machine:x64', '/nodefaultlib', '/entry:probe_entry',
        '/subsystem:console', '/wx', "/out:$exe", $obj) + $libraries)
    Invoke-Tool $exe @()

    $imports = Invoke-Tool (Join-Path $VcTools 'dumpbin.exe') @('/nologo', '/imports', $exe)
    if ($Diagnostics) {
        $imports | Set-Content -LiteralPath (Join-Path $Diagnostics "$Name.exe-imports.txt")
    }
    $dlls = @($imports | ForEach-Object { if ($_ -match '^\s+(\S+\.dll)\s*$') { $Matches[1] } })
    $entries = @($imports | ForEach-Object { if ($_ -match '^\s+[0-9A-Fa-f]+\s+([A-Za-z_][A-Za-z_0-9]*)\s*$') { $Matches[1] } })
    if ($imports -match 'delay load imports' -or $dlls.Count -ne 1 -or $dlls[0] -ne 'kernel32.dll' -or
        @(Compare-Object $entries $Expected -CaseSensitive).Count -ne 0) {
        throw "Unexpected PE imports for ${Name}:`n$($imports -join "`n")"
    }
    Write-Output "Built and ran $Name; PE imports: $($entries -join ', ')."
}

$find = Join-Path $out 'find.txt'
Set-Content -LiteralPath $find -Value 'Windows.Win32.Storage.FileSystem.FindFirstFile*',
    'Windows.Win32.Storage.FileSystem.FindClose', 'Windows.Win32.Storage.FileSystem.CreateFileW',
    'Windows.Win32.System.Threading.ExitProcess', 'Windows.Win32.System.Com.CoInitializeEx'
$findOptions = @{
    Generator = $Generator; Metadata = $Metadata; Exports = $find; Compiler = $compiler; Librarian = $librarian
}
& $generatorScript @findOptions -Output "$out\opaque" -DirectCoff
& $generatorScript @findOptions -Output "$out\eager" -TypeClosure -DirectCoff
foreach ($lib in Get-ChildItem -LiteralPath "$out\opaque" -Filter '*.lib' -File) {
    if ((Get-FileHash -LiteralPath $lib.FullName).Hash -ne (Get-FileHash -LiteralPath "$out\eager\$($lib.Name)").Hash) {
        throw "Type closure changed import archive $($lib.Name)"
    }
}
$opaque = Get-Content -LiteralPath "$out\opaque\win32\imports.h" -Raw
$closure = Get-Content -LiteralPath "$out\eager\win32\imports.h" -Raw
if ($opaque -cmatch '\b(?:FINDEX_INFO_LEVELS|FILETIME)\b' -or
    $closure -cnotmatch 'CoInitializeEx\(void\* arg1, unsigned int arg2\)' -or
    $closure -cnotmatch 'FindFirstFileExFromAppW\([^;]*, unsigned int arg6\) noexcept;') {
    throw 'Unexpected enum ABI types in the opaque or type-closure header.'
}
Test-Probe 'eager' '' @('ExitProcess', 'FindClose', 'FindFirstFileExW', 'FindFirstFileW')

$delay = Join-Path $out 'find-delay.txt'
Set-Content -LiteralPath $delay -Value 'Windows.Win32.Storage.FileSystem.FindFirstFileExW'
& $generatorScript @findOptions -Output "$out\delay" -Delay $delay -TypeClosure
$loader = @('FreeLibrary', 'GetLastError', 'GetProcAddress', 'LoadLibraryExW', 'SetLastError')
Test-Probe 'delay' 'CPPWIN32_CLOSURE_DELAY' ($loader + @('ExitProcess', 'FindClose', 'FindFirstFileW'))

$fixture = Join-Path $out 'fixture.dll'
Add-Type -Path "$PSScriptRoot\fixture.cs" -OutputAssembly $fixture -CompilerOptions '/unsafe'
$fixtureExports = Join-Path $out 'fixture.txt'
$fixtureDelay = Join-Path $out 'fixture-delay.txt'
Set-Content -LiteralPath $fixtureExports -Value 'Fixture.MissingEnum', 'Fixture.Widths', 'Fixture.GetLastError',
    'Fixture.ExitProcess', 'Fixture.PackedPointer'
Set-Content -LiteralPath $fixtureDelay -Value 'Fixture.MissingEnum win32-bool 1'
& $generatorScript -Generator $Generator -Metadata $fixture -Exports $fixtureExports -Delay $fixtureDelay `
    -Output "$out\fixture" -Compiler $compiler -Librarian $librarian -TypeClosure -DirectCoff
Test-Probe 'fixture' 'CPPWIN32_CLOSURE_FIXTURE' ($loader + @('ExitProcess'))

$invalid = Join-Path $out 'invalid.txt'
Set-Content -LiteralPath $invalid -Value 'Fixture.ExplicitPointer'
$result = & $Generator -input $fixture -imports $invalid -output "$out\invalid" -type-closure 2>&1
if ($LASTEXITCODE -eq 0 -or ($result -join "`n") -notmatch 'Unsupported C\+\+ structure layout: Fixture.Overlaid' -or
    (Test-Path -LiteralPath "$out\invalid")) {
    throw "Expected unsupported layout to be rejected before creating output: $result"
}
