#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateSet('Build', 'LegacyNamespace', 'ImportsMSVC', 'ImportsLLVM', 'MsbuildLinkOrder',
        'C99MSVC', 'C99LLVM', 'CppTypeClosureMSVC', 'CppTypeClosureLLVM', 'MetadataRoundTrip')]
    [string]$Suite,

    [Parameter(Mandatory)]
    [string]$Output,

    [string]$Packages,
    [string]$DotNet = 'dotnet.exe'
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
$diagnostics = Join-Path $outputPath 'diagnostics'
New-Item -ItemType Directory -Force -Path $diagnostics | Out-Null
$generatorDir = Join-Path $outputPath 'generator'
$generator = Join-Path $generatorDir 'cppwin32.exe'

function Get-VisualStudio {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $install = & $vswhere -latest -products '*' -version '[17.0,18.0)' `
        -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if ($LASTEXITCODE -ne 0 -or !$install) {
        throw 'Visual Studio 2022 with the MSVC x64 toolset is required.'
    }
    return $install
}

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Tool exited with code $LASTEXITCODE"
    }
}

function Assert-GeneratedText([string]$Root, [string]$File, [string]$Pattern) {
    $path = Join-Path $Root $File
    if ((Get-Content -LiteralPath $path -Raw) -cnotmatch $Pattern) {
        throw "$path is missing expected content: $Pattern"
    }
}

function Get-ImportMetadata([string]$PackagesRoot) {
    $packageList = [xml](Get-Content -LiteralPath "$PSScriptRoot\ImportDemo\packages.config" -Raw)
    $metadataPackage = $packageList.SelectSingleNode('/packages/package[@id="Microsoft.Windows.SDK.Win32Metadata"]')
    if (!$metadataPackage) {
        throw 'Microsoft.Windows.SDK.Win32Metadata is missing from ImportDemo\packages.config.'
    }
    (Get-Item -LiteralPath "$PackagesRoot\$($metadataPackage.id).$($metadataPackage.version)\Windows.Win32.winmd").FullName
}

function Get-LlvmTools([switch]$C99) {
    $llvm = Join-Path $env:ProgramFiles 'LLVM\bin'
    $tools = @('clang-cl.exe', 'lld-link.exe')
    if ($C99) { $tools += 'clang.exe' }
    foreach ($tool in $tools) {
        Get-Item -LiteralPath (Join-Path $llvm $tool) | Out-Null
    }
    $llvm
}

if ($Suite -eq 'Build') {
    $msbuild = Join-Path (Get-VisualStudio) 'MSBuild\Current\Bin\amd64\MSBuild.exe'
    Invoke-Tool $msbuild @("$repo\cppwin32\cppwin32.sln", '-nologo', '-verbosity:minimal',
        '-property:Configuration=Release', '-property:Platform=x64', '-property:PlatformToolset=v143',
        "-property:OutDir=$generatorDir\", "-property:IntDir=$outputPath\generator-obj\",
        '-fileLogger', "-fileLoggerParameters:LogFile=$diagnostics\generator-build.log")
    Get-Item -LiteralPath $generator | Out-Null
    exit 0
}

Get-Item -LiteralPath $generator | Out-Null
if ($Suite -eq 'LegacyNamespace') {
    $projection = Join-Path $outputPath 'legacy-namespace\win32'
    if (Test-Path -LiteralPath $projection) {
        throw "Legacy smoke requires fresh output: $projection"
    }
    Push-Location "$repo\cppwin32"
    try {
        Invoke-Tool $generator @('-input', "$PSScriptRoot\Windows.Win32.winmd",
            '-output', (Split-Path -Parent $projection))
    }
    finally {
        Pop-Location
    }

    $namespace = 'Windows.Win32.Automation'
    Assert-GeneratedText $projection 'base.h' '#define CPPWIN32_VERSION'
    Assert-GeneratedText $projection "$namespace.h" ('#include "win32/impl/{0}\.2\.h"' -f [regex]::Escape($namespace))
    Assert-GeneratedText $projection "impl\$namespace.0.h" 'enum class CALLCONV : int32_t\s*\{[^}]*CC_STDCALL = 4,'
    Assert-GeneratedText $projection "impl\$namespace.1.h" '#include "win32/impl/complex_structs\.h"'
    Assert-GeneratedText $projection "impl\$namespace.2.h" '#include "win32/impl/complex_interfaces\.h"'
    Assert-GeneratedText $projection 'impl\complex_structs.h' 'struct POINT\s*\{\s*int32_t x;\s*int32_t y;\s*\};'
    Assert-GeneratedText $projection 'impl\complex_interfaces.h' '#define WIN32_complex_interfaces_H'
    Write-Output 'Legacy projection emitted the Automation headers, CALLCONV, and POINT.'
    exit 0
}

if (!$Packages) {
    $Packages = Join-Path $outputPath 'packages'
}
$vs = Get-VisualStudio
& "$vs\Common7\Tools\Launch-VsDevShell.ps1" -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
if ($env:VSCMD_ARG_TGT_ARCH -ne 'x64' -or $env:VSCMD_ARG_HOST_ARCH -ne 'x64' -or !$env:VCToolsInstallDir) {
    throw 'Visual Studio did not initialize the x64 host and target environment.'
}
$vcTools = Join-Path $env:VCToolsInstallDir 'bin\Hostx64\x64'

if ($Suite -eq 'MetadataRoundTrip') {
    $probeDiagnostics = Join-Path $diagnostics 'MetadataRoundTrip'
    & "$repo\samples\MetadataRoundTrip\Build-Sample.ps1" -Generator $generator -VcTools $vcTools `
        -Output "$outputPath\metadata-roundtrip" -Diagnostics $probeDiagnostics `
        -LlvmTools (Get-LlvmTools -C99) -DotNet $DotNet 2>&1 |
        Tee-Object -FilePath "$diagnostics\metadata-roundtrip.log"
    exit 0
}

$packagePath = (Resolve-Path -LiteralPath $Packages).Path

if ($Suite -eq 'MsbuildLinkOrder') {
    $metadata = Get-ImportMetadata $packagePath
    $probeOutput = Join-Path $outputPath 'msbuild-link-order'
    if (Test-Path -LiteralPath $probeOutput) {
        throw "MSBuild link-order probe requires fresh output: $probeOutput"
    }
    try {
        & "$PSScriptRoot\ImportDemo\Test-MsbuildLinkOrder.ps1" -Generator $generator `
            -Metadata $metadata -Output $probeOutput
    }
    finally {
        if (Test-Path -LiteralPath $probeOutput -PathType Container) {
            $probeDiagnostics = Join-Path $diagnostics 'msbuild-link-order'
            New-Item -ItemType Directory -Force -Path $probeDiagnostics | Out-Null
            Get-ChildItem -LiteralPath $probeOutput -File |
                Where-Object { $_.Name -like '*.log' -or $_.Name -like '*.imports.txt' } |
                ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $probeDiagnostics }
        }
    }
    exit 0
}

$projectionSuites = @{
    C99MSVC = 'Test-C99.ps1'
    C99LLVM = 'Test-C99.ps1'
    CppTypeClosureMSVC = 'Test-CppTypeClosure.ps1'
    CppTypeClosureLLVM = 'Test-CppTypeClosure.ps1'
}
if ($projectionSuites.ContainsKey($Suite)) {
    $probeOutput = Join-Path $outputPath $Suite
    if (Test-Path -LiteralPath $probeOutput) {
        throw "Projection suite requires fresh output: $probeOutput"
    }
    $probeDiagnostics = Join-Path $diagnostics $Suite
    New-Item -ItemType Directory -Force -Path $probeDiagnostics | Out-Null
    $runProbe = @{
        Generator = $generator
        Metadata = Get-ImportMetadata $packagePath
        VcTools = $vcTools
        Output = $probeOutput
        Diagnostics = $probeDiagnostics
    }
    if ($Suite -like '*LLVM') {
        $runProbe.LlvmTools = Get-LlvmTools -C99:($Suite -eq 'C99LLVM')
    }
    & "$PSScriptRoot\ImportDemo\$($projectionSuites[$Suite])" @runProbe 2>&1 |
        Tee-Object -FilePath "$probeDiagnostics\suite.log"
    # The probes assert native command failures before reporting suite success.
    exit 0
}

$runDemo = @{
    Generator = $generator
    VcTools = $vcTools
    Packages = $packagePath
    VerifyFailurePaths = $true
}
$demo = Join-Path $PSScriptRoot 'ImportDemo\Build-Demo.ps1'
if ($Suite -eq 'ImportsMSVC') {
    & $demo @runDemo -Output "$outputPath\imports-def-msvc" -Diagnostics $diagnostics
    & $demo @runDemo -Output "$outputPath\imports-coff-msvc" -Diagnostics $diagnostics -DirectCoff
}
else {
    $llvm = Get-LlvmTools
    & $demo @runDemo -Output "$outputPath\imports-coff-llvm" -Diagnostics $diagnostics -DirectCoff -LlvmTools $llvm
}

# The fixture expects a native command to fail. Report the suite result to the CI shell.
exit 0
