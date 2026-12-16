[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Generator,
    [Parameter(Mandatory)][string]$Metadata,
    [Parameter(Mandatory)][string]$Exports,
    [Parameter(Mandatory)][string]$Output,
    [string]$Delay,
    [string]$Compiler = 'cl.exe',
    [string]$Librarian = 'lib.exe',
    [switch]$DirectCoff,
    [switch]$C99,
    [switch]$RecursiveTypes
)

$ErrorActionPreference = 'Stop'

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Tool exited with code $LASTEXITCODE"
    }
}

$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$generatorArgs = @('-input', $Metadata, '-imports', $Exports, '-output', $outputPath)
if ($Delay) {
    $generatorArgs += @('-delay', $Delay)
}
if ($DirectCoff) {
    $generatorArgs += '-coff'
}
if ($C99) {
    $generatorArgs += '-c99'
}
if ($RecursiveTypes) {
    $generatorArgs += '-recursive-types'
}
Invoke-Tool $Generator $generatorArgs
if (!$DirectCoff) {
    foreach ($def in Get-ChildItem -LiteralPath $outputPath -Filter '*.def' -File) {
        $library = Join-Path $outputPath "$($def.BaseName).lib"
        Invoke-Tool $Librarian @('/nologo', '/machine:x64', "/def:$($def.FullName)", "/out:$library")
    }
}

$stubs = Join-Path $outputPath 'delay_stubs.cpp'
if (Test-Path -LiteralPath $stubs -PathType Leaf) {
    $compileArgs = @('/nologo', '/c', '/std:c++17', '/O2', '/Gy', '/Zl', '/W4', '/WX',
        "/I$outputPath", "/I$PSScriptRoot")
    if ([IO.Path]::GetFileNameWithoutExtension($Compiler) -eq 'clang-cl') {
        $compileArgs += '--target=x86_64-pc-windows-msvc'
    }
    $stubObj = Join-Path $outputPath 'delay_stubs.obj'
    $runtimeObj = Join-Path $outputPath 'delay_load.obj'
    $stubArgs = if ($C99) { $compileArgs } else { $compileArgs + '/X' }
    Invoke-Tool $Compiler ($stubArgs + @("/Fo$stubObj", $stubs))
    Invoke-Tool $Compiler ($compileArgs + @('/X', "/Fo$runtimeObj", (Join-Path $PSScriptRoot 'delay_load.cpp')))
    Invoke-Tool $Librarian @('/nologo', '/machine:x64', "/out:$outputPath\cppwin32-delay.lib", $stubObj, $runtimeObj)
}
