#requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Generator,
    [Parameter(Mandatory)][string]$VcTools,
    [Parameter(Mandatory)][string]$Output,
    [Parameter(Mandatory)][string]$Diagnostics,
    [Parameter(Mandatory)][string]$LlvmTools,
    [string]$DotNet = 'dotnet.exe'
)

$ErrorActionPreference = 'Stop'
$outputPath = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
if (Test-Path -LiteralPath $outputPath) {
    throw "Metadata round-trip requires fresh output: $outputPath"
}
New-Item -ItemType Directory -Path $outputPath | Out-Null
New-Item -ItemType Directory -Force -Path $Diagnostics | Out-Null
$msbuild = (Get-Command MSBuild.exe -CommandType Application | Select-Object -First 1).Source
$dumpbin = Join-Path $VcTools 'dumpbin.exe'
$metadata = Join-Path $outputPath 'RoundTrip.winmd'
$dotnetPath = (Get-Command $DotNet -CommandType Application | Select-Object -First 1).Source

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Tool exited with code $LASTEXITCODE"
    }
}

function Assert-Pe([string]$Binary, [string]$Name, [switch]$Exports) {
    $switch = if ($Exports) { '/exports' } else { '/imports' }
    $listing = @(Invoke-Tool $dumpbin @('/nologo', $switch, $Binary))
    $listing | Set-Content -LiteralPath "$Diagnostics\$Name.txt"
    if ($Exports) {
        $entries = @($listing | ForEach-Object {
            if ($_ -match '^\s+\d+\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+(\S+)(?:\s+=.*)?\s*$') { $Matches[1] }
        })
    } else {
        $dlls = @($listing | ForEach-Object {
            if ($_ -match '^\s+(\S+\.dll)\s*$') { $Matches[1] }
        })
        if ($dlls.Count -ne 1 -or $dlls[0] -cne 'cppwin32-roundtrip.dll' -or
            $listing -match 'delay load imports') {
            throw "Unexpected imports for $Binary. See $Diagnostics\$Name.txt"
        }
        $entries = @($listing | ForEach-Object {
            if ($_ -match '^\s+[0-9A-Fa-f]+\s+([A-Za-z_][A-Za-z_0-9]*)\s*$') { $Matches[1] }
        })
    }
    if (@(Compare-Object $entries @('RoundTripInitialize', 'RoundTripApply') -CaseSensitive).Count -ne 0) {
        throw "Unexpected PE names for $Binary. See $Diagnostics\$Name.txt"
    }
}

$oldPath = $env:PATH
$oldDotnetRoot = $env:DOTNET_ROOT
try {
    $env:PATH = "$(Split-Path -Parent $dotnetPath);$env:PATH"
    $env:DOTNET_ROOT = Split-Path -Parent $dotnetPath
    Invoke-Tool $dotnetPath @('build', "$PSScriptRoot\metadata\Metadata.proj",
        "-p:RoundTripOutput=$outputPath", '-v:minimal') 2>&1 |
        Tee-Object -FilePath "$Diagnostics\metadata.log"
}
finally {
    $env:PATH = $oldPath
    $env:DOTNET_ROOT = $oldDotnetRoot
}
Get-Item -LiteralPath $metadata | Out-Null

foreach ($project in @('producer\Producer', 'consumer\Client')) {
    $name = Split-Path -Leaf $project
    $log = "$Diagnostics\$name.log"
    Invoke-Tool $msbuild @("$PSScriptRoot\$project.vcxproj", '/nologo', '/v:minimal',
        '/p:Configuration=Release', '/p:Platform=x64', "/p:RoundTripOutput=$outputPath",
        "/p:Generator=$Generator", "/p:Metadata=$metadata", '/fl',
        "/flp:logfile=$log;verbosity=diagnostic")
    if (Select-String -LiteralPath $log -Pattern '(?i)including file:.*RoundTrip\.h' -Quiet) {
        throw "A projected project included the original contract: $log"
    }
}

$clientLog = Get-Content -LiteralPath "$Diagnostics\Client.log" -Raw
$archive = Join-Path $outputPath 'cpp\cppwin32-roundtrip.dll.lib'
if (!$clientLog.Contains($archive) -or
    $clientLog -notmatch '/NODEFAULTLIB' -or $clientLog -notmatch '/X(?:\s|")') {
    throw 'The C++ client must use /X, /NODEFAULTLIB, and the directly generated import archive.'
}
$binary = Join-Path $outputPath 'bin'
Invoke-Tool "$binary\roundtrip-client.exe" @()
Assert-Pe "$binary\cppwin32-roundtrip.dll" 'msvc-exports' -Exports
Assert-Pe "$binary\roundtrip-client.exe" 'client-imports'

$llvm = Join-Path $outputPath 'llvm'
New-Item -ItemType Directory -Path $llvm | Out-Null
Invoke-Tool (Join-Path $LlvmTools 'clang.exe') @('--target=x86_64-pc-windows-msvc', '-std=c99',
    '-pedantic-errors', '-Wall', '-Wextra', '-Werror', '-Wstrict-prototypes', '-O2', '-fno-stack-protector',
    '-c', '-I', "$outputPath\c99", '-o', "$llvm\roundtrip.obj", "$PSScriptRoot\producer\roundtrip.c")
Invoke-Tool (Join-Path $LlvmTools 'lld-link.exe') @('/nologo', '/dll', '/noentry', '/nodefaultlib',
    '/machine:x64', '/wx', "/out:$llvm\cppwin32-roundtrip.dll", "$llvm\roundtrip.obj",
    "/implib:$llvm\unused-producer.lib")
Copy-Item -LiteralPath "$binary\roundtrip-client.exe" -Destination $llvm
Invoke-Tool "$llvm\roundtrip-client.exe" @()
Assert-Pe "$llvm\cppwin32-roundtrip.dll" 'clang-c99-exports' -Exports
Write-Output 'Header -> WinMD -> C++/direct COFF -> C DLL round-trip passed with MSVC and strict Clang C99.'
