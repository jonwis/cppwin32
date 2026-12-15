[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Generator,
    [Parameter(Mandatory)][string]$VcTools,
    [Parameter(Mandatory)][string]$Output,
    [string]$LlvmTools,
    [string]$Packages,
    [switch]$VerifyFailurePaths
)

$ErrorActionPreference = 'Stop'

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Tool exited with code $LASTEXITCODE"
    }
}

$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (!$Packages) {
    $Packages = Join-Path $outputPath 'packages'
    Invoke-Tool 'nuget.exe' @('restore', "$PSScriptRoot\packages.config", '-PackagesDirectory', $Packages, '-NonInteractive')
}
$packageList = [xml](Get-Content -LiteralPath "$PSScriptRoot\packages.config" -Raw)
$packagePaths = @{}
foreach ($package in $packageList.packages.package) {
    $packagePaths[$package.id] = (Resolve-Path -LiteralPath (Join-Path $Packages "$($package.id).$($package.version)")).Path
}
$metadata = Join-Path $packagePaths['Microsoft.Windows.SDK.Win32Metadata'] 'Windows.Win32.winmd'
$sdkTools = $packagePaths['Microsoft.Windows.SDK.BuildTools']
$rc = (Get-ChildItem -LiteralPath "$sdkTools\bin" -Directory | ForEach-Object {
    Get-Item -LiteralPath "$($_.FullName)\x64\rc.exe"
}).FullName
$compiler = Join-Path $VcTools 'cl.exe'
$linker = Join-Path $VcTools 'link.exe'
$librarian = Join-Path $VcTools 'lib.exe'
$compileArgs = @('/nologo', '/c', '/std:c++17', '/O2', '/Gy', '/Zl', '/X', '/W4', '/WX')
if ($LlvmTools) {
    $compiler = Join-Path $LlvmTools 'clang-cl.exe'
    $linker = Join-Path $LlvmTools 'lld-link.exe'
    $compileArgs += '--target=x86_64-pc-windows-msvc'
}

$imports = Join-Path $outputPath 'imports'
$generatorScript = Join-Path $PSScriptRoot '..\..\cppwin32\New-ImportLibraries.ps1'
& $generatorScript -Generator $Generator -Metadata $metadata -Exports "$PSScriptRoot\exports.txt" `
    -Delay "$PSScriptRoot\delay.txt" -Output $imports -Compiler $compiler -Librarian $librarian

$obj = Join-Path $outputPath 'demo.obj'
$res = Join-Path $outputPath 'demo.res'
$exe = Join-Path $outputPath 'demo.exe'
Invoke-Tool $compiler ($compileArgs + @("/I$imports", "/Fo$obj", "$PSScriptRoot\demo.cpp"))
Invoke-Tool $rc @('/nologo', '/x', '/fo', $res, "$PSScriptRoot\demo.rc")

$libraries = @(Get-ChildItem -LiteralPath $imports -Filter '*.lib' -File | Select-Object -ExpandProperty FullName)
Invoke-Tool $linker (@('/nologo', '/machine:x64', '/nodefaultlib', '/entry:demo_entry', '/subsystem:console',
    '/opt:ref', "/out:$exe", $obj, $res) + $libraries)

Invoke-Tool $exe @()
$actual = & (Join-Path $VcTools 'dumpbin.exe') /nologo /imports $exe
if ($LASTEXITCODE -ne 0) {
    throw 'Could not inspect the demo imports'
}
$actualEntries = @($actual | ForEach-Object {
    if ($_ -match '^\s+[0-9A-Fa-f]+\s+([A-Za-z_][A-Za-z_0-9]*)\s*$') { $Matches[1] }
})
$expectedEntries = @('CloseHandle', 'ExitProcess', 'FreeLibrary', 'GetLastError',
    'GetProcAddress', 'LoadLibraryExW', 'SetLastError')
$dlls = @($actual | ForEach-Object { if ($_ -match '^\s+(\S+\.dll)\s*$') { $Matches[1] } })
if (@(Compare-Object $actualEntries $expectedEntries -CaseSensitive).Count -ne 0 -or
    $dlls.Count -ne 1 -or $dlls[0] -ne 'kernel32.dll' -or
    $actual -match 'delay load imports') {
    throw "Unexpected PE imports:`n$($actual -join "`n")"
}
Write-Output "Built and ran $exe using only generated Win32 imports."

if ($VerifyFailurePaths) {
    $fixture = Join-Path $outputPath 'fixture'
    New-Item -ItemType Directory -Path $fixture | Out-Null
    $fixtureMetadata = Join-Path $fixture 'fixture.dll'
    $fixtureImports = Join-Path $fixture 'imports'
    Add-Type -Path "$PSScriptRoot\fixture.cs" -OutputAssembly $fixtureMetadata -CompilerOptions '/unsafe'
    & $generatorScript -Generator $Generator -Metadata $fixtureMetadata -Exports "$PSScriptRoot\fixture-exports.txt" `
        -Delay "$PSScriptRoot\fixture-delay.txt" -Output $fixtureImports -Compiler $compiler -Librarian $librarian

    $decoy = Join-Path $fixture 'cppwin32-delay-fixture-e52f0a.dll'
    $decoyObj = Join-Path $fixture 'decoy.obj'
    $fixtureObj = Join-Path $fixture 'fixture.obj'
    $fixtureExe = Join-Path $fixture 'fixture.exe'
    $source = Join-Path $PSScriptRoot 'fixture.cpp'
    Invoke-Tool $compiler ($compileArgs + @('/DCPPWIN32_DECOY', "/Fo$decoyObj", $source))
    Invoke-Tool $linker @('/nologo', '/machine:x64', '/nodefaultlib', '/dll', '/noentry', "/out:$decoy", $decoyObj)

    $fixtureLibraries = @(Get-ChildItem -LiteralPath $fixtureImports -Filter '*.lib' -File | Select-Object -ExpandProperty FullName)
    Invoke-Tool $compiler ($compileArgs + @("/I$fixtureImports", "/Fo$fixtureObj", $source))
    Invoke-Tool $linker (@('/nologo', '/machine:x64', '/nodefaultlib', '/entry:fixture_entry',
        '/subsystem:console', '/opt:ref', "/out:$fixtureExe", $fixtureObj) + $fixtureLibraries)
    Invoke-Tool $fixtureExe @()
    $invalidDelay = Join-Path $fixture 'invalid-delay.txt'
    $invalidImports = Join-Path $fixture 'invalid-imports'
    $delayEntries = Get-Content -LiteralPath "$PSScriptRoot\fixture-delay.txt"
    Set-Content -LiteralPath $invalidDelay -Value ($delayEntries -replace '^Fixture\.MissingHResult .+$', 'Fixture.MissingHResult hresult 2')
    $failure = & $Generator -input $fixtureMetadata -output $invalidImports `
        -imports "$PSScriptRoot\fixture-exports.txt" -delay $invalidDelay 2>&1
    if ($LASTEXITCODE -eq 0 -or ($failure -join "`n") -notmatch 'Fallback cannot safely clear parameter 2') {
        throw "Expected an in/out parameter to be rejected: $failure"
    }
    Write-Output 'Verified export aliases, last-error preservation, missing DLL and export fallbacks, and in/out rejection.'
}
