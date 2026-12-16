[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Generator,
    [Parameter(Mandatory)][string]$Metadata,
    [Parameter(Mandatory)][string]$Output
)

$ErrorActionPreference = 'Stop'
$outputPath = (New-Item -ItemType Directory -Path $Output).FullName
$msbuild = (Get-Command MSBuild.exe -CommandType Application | Select-Object -First 1).Source
$dumpbin = (Get-Command dumpbin.exe -CommandType Application | Select-Object -First 1).Source
$cppwin32 = (Resolve-Path -LiteralPath "$PSScriptRoot\..\..\cppwin32").Path
$targets = Join-Path $cppwin32 'CppWin32.ImportLibraries.targets'
$project = Join-Path $outputPath 'MsbuildLinkOrder.vcxproj'
Copy-Item -LiteralPath "$PSScriptRoot\MsbuildLinkOrder.vcxproj", "$PSScriptRoot\MsbuildLinkOrder.cpp" `
    -Destination $outputPath

$exports = Join-Path $outputPath 'exports.txt'
Set-Content -LiteralPath $exports -Encoding ascii -NoNewline `
    -Value "Windows.Win32.UI.HiDpi.GetDpiForSystem`r`n"
$generated = 'generated imports'
$empty = 'empty imports'
& "$cppwin32\New-ImportLibraries.ps1" -Generator $Generator -Metadata $Metadata `
    -Exports $exports -Output (Join-Path $outputPath $generated) -DirectCoff
New-Item -ItemType Directory -Path (Join-Path $outputPath $empty) | Out-Null

function Invoke-Probe([string]$Case, [string[]]$Properties, [string]$ExpectedError) {
    $log = Join-Path $outputPath "$Case.log"
    & $msbuild $project /nologo /v:quiet /fl "/flp:logfile=$log;verbosity=diagnostic" `
        /p:Configuration=Release /p:Platform=x64 "/p:ProbeCase=$Case" @Properties | Out-Null
    $result = $LASTEXITCODE
    if ($ExpectedError) {
        if ($result -eq 0 -or !(Select-String -LiteralPath $log -SimpleMatch "error ${ExpectedError}:" -Quiet)) {
            throw "Expected $ExpectedError for $Case. See $log"
        }
        return
    }
    if ($result -ne 0) {
        throw "MSBuild failed for $Case (exit $result). See $log"
    }

    $exe = Join-Path $outputPath "$Case\bin\MsbuildLinkOrder.exe"
    & $exe
    if ($LASTEXITCODE -ne 0) {
        throw "$exe failed (exit $LASTEXITCODE)"
    }
    $imports = & $dumpbin /nologo /imports $exe
    if ($LASTEXITCODE -ne 0) {
        throw "dumpbin failed for $exe (exit $LASTEXITCODE)"
    }
    $imports | Set-Content -LiteralPath (Join-Path $outputPath "$Case.imports.txt")
    $dll = ''
    [pscustomobject]@{
        Searches = @(Select-String -LiteralPath $log -Pattern '^\s+Searching (.+\.lib):' | ForEach-Object {
            $_.Matches[0].Groups[1].Value
        })
        Imports = @(foreach ($line in $imports) {
            if ($line -match '^    (\S+\.dll)\s*$') {
                $dll = $Matches[1]
            }
            elseif ($dll -and $line -match '^\s+[0-9A-Fa-f]+\s+([A-Za-z_][A-Za-z_0-9]*)\s*$') {
                "$dll!$($Matches[1])"
            }
        })
    }
}

$importTarget = "/p:CppWin32ImportTargets=$targets"
$control = Invoke-Probe 'control' @()
$unset = Invoke-Probe 'unset' @($importTarget)
$enabled = Invoke-Probe 'enabled' @($importTarget, "/p:CppWin32ImportLibrariesDir=$generated")
Invoke-Probe 'missing' @($importTarget, '/p:CppWin32ImportLibrariesDir=missing imports') 'CPPWIN32001'
Invoke-Probe 'empty' @($importTarget, "/p:CppWin32ImportLibrariesDir=$empty") 'CPPWIN32002'

$sdkUser = @($control.Searches -match '\\um\\x64\\user32\.lib$')
if (!$sdkUser -or ($control.Searches -join "`n") -cne ($unset.Searches -join "`n")) {
    throw "Importing the target without configuring it changed SDK link order. See $outputPath"
}

$archive = Join-Path $outputPath "$generated\user32.dll.lib"
$generatedIndex = [Array]::IndexOf($enabled.Searches, $archive)
$sdkIndex = [Array]::IndexOf($enabled.Searches, $sdkUser[0])
if ($generatedIndex -lt 0 -or $sdkIndex -le $generatedIndex) {
    throw "Expected $archive to be searched before $($sdkUser[0]). See $outputPath"
}

$userImport = 'user32.dll!GetDpiForSystem'
if ($enabled.Imports -cnotcontains $userImport -or $enabled.Imports -notcontains 'kernel32.dll!GetCurrentProcessId' -or
    $unset.Imports -notcontains $userImport -or $unset.Imports -ccontains $userImport) {
    throw "Expected generated user32.dll and SDK kernel32.dll imports with opt-in, and SDK User32 without it. See $outputPath"
}

Write-Output "Generated archive search #$($generatedIndex + 1): $archive"
Write-Output "SDK User32 archive search #$($sdkIndex + 1): $($sdkUser[0])"
Write-Output "Verified generated GetDpiForSystem, SDK GetCurrentProcessId, unchanged search order when unset, and missing/empty directory errors. Logs: $outputPath"
