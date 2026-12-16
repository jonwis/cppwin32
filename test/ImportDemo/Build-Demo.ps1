[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Generator,
    [Parameter(Mandatory)][string]$VcTools,
    [Parameter(Mandatory)][string]$Output,
    [string]$LlvmTools,
    [string]$Packages,
    [switch]$VerifyFailurePaths,
    [switch]$DirectCoff,
    [string]$Diagnostics
)

$ErrorActionPreference = 'Stop'

function Invoke-Tool([string]$Tool, [string[]]$Arguments) {
    & $Tool @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Tool exited with code $LASTEXITCODE"
    }
}

function Get-PeImports([string]$File) {
    $listing = Invoke-Tool (Join-Path $VcTools 'dumpbin.exe') @('/nologo', '/imports', $File)
    if ($Diagnostics) {
        $name = "$(Split-Path -Leaf $outputPath)-$(Split-Path -Leaf $File)-imports.txt"
        $listing | Set-Content -LiteralPath (Join-Path $Diagnostics $name)
    }
    $listing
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
    -Delay "$PSScriptRoot\delay.txt" -Output $imports -Compiler $compiler -Librarian $librarian -DirectCoff:$DirectCoff

$obj = Join-Path $outputPath 'demo.obj'
$res = Join-Path $outputPath 'demo.res'
$exe = Join-Path $outputPath 'demo.exe'
Invoke-Tool $compiler ($compileArgs + @("/I$imports", "/Fo$obj", "$PSScriptRoot\demo.cpp"))
Invoke-Tool $rc @('/nologo', '/x', '/fo', $res, "$PSScriptRoot\demo.rc")

$libraries = @(Get-ChildItem -LiteralPath $imports -Filter '*.lib' -File | Select-Object -ExpandProperty FullName)
Invoke-Tool $linker (@('/nologo', '/machine:x64', '/nodefaultlib', '/entry:demo_entry', '/subsystem:console',
    '/opt:ref', "/out:$exe", $obj, $res) + $libraries)

Invoke-Tool $exe @()
$actual = Get-PeImports $exe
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

if ($DirectCoff) {
    $eagerImports = Join-Path $outputPath 'eager-imports'
    $repeatImports = Join-Path $outputPath 'repeat-imports'
    $exports = "$PSScriptRoot\exports.txt"
    $reversedExports = Join-Path $outputPath 'reversed-exports.txt'
    $names = Get-Content -LiteralPath $exports
    [Array]::Reverse($names)
    Set-Content -LiteralPath $reversedExports -Value $names
    foreach ($run in @(@{ Exports = $exports; Output = $eagerImports },
            @{ Exports = $reversedExports; Output = $repeatImports })) {
        & $generatorScript @run -Generator $Generator -Metadata $metadata -DirectCoff `
            -Compiler 'unused-compiler.exe' -Librarian 'unused-librarian.exe'
        if (Get-ChildItem -LiteralPath $run.Output -File | Where-Object Extension -ne '.lib') {
            throw "Direct COFF generation emitted an intermediate file in $($run.Output)"
        }
    }
    $kernel = Join-Path $eagerImports 'kernel32.dll.lib'
    $user = Join-Path $eagerImports 'user32.dll.lib'
    foreach ($library in @($kernel, $user)) {
        $repeat = Join-Path $repeatImports (Split-Path -Leaf $library)
        if ((Get-FileHash -LiteralPath $library).Hash -ne (Get-FileHash -LiteralPath $repeat).Hash) {
            throw "Direct COFF generation was not deterministic for $library"
        }
    }

    $probe = "$PSScriptRoot\coff.cpp"
    $eagerExe = Join-Path $outputPath 'coff-eager.exe'
    $eagerObj = Join-Path $outputPath 'coff-eager.obj'
    Invoke-Tool $compiler ($compileArgs + @("/I$eagerImports", "/Fo$eagerObj", $probe))
    Invoke-Tool $linker @('/nologo', '/machine:x64', '/nodefaultlib', '/entry:probe_entry', '/subsystem:console',
        '/wx', "/out:$eagerExe", $eagerObj, $kernel, $user)
    Invoke-Tool $eagerExe @()
    $eagerPe = (Get-PeImports $eagerExe) -join "`n"
    if ($eagerPe -match 'delay load imports' -or
        $eagerPe -notmatch '(?m)^\s+kernel32\.dll\s*\n(?:[^\n]+\n)*?\s+[0-9A-Fa-f]+\s+ExitProcess\s*$' -or
        $eagerPe -notmatch '(?m)^\s+user32\.dll\s*\n(?:[^\n]+\n)*?\s+[0-9A-Fa-f]+\s+GetDpiForSystem\s*$') {
        throw "Unexpected eager PE imports:`n$eagerPe"
    }

    if (!$LlvmTools) {
        $delayExe = Join-Path $outputPath 'coff-native-delay.exe'
        $delayObj = Join-Path $outputPath 'coff-native-delay.obj'
        Invoke-Tool $compiler @('/nologo', '/std:c++17', '/O2', '/W4', '/WX', '/DCPPWIN32_NATIVE_DELAY',
            "/I$eagerImports", "/Fo$delayObj", $probe, '/link', '/machine:x64', '/wx', '/nodefaultlib:user32.lib',
            '/delayload:user32.dll', "/out:$delayExe", $user, 'delayimp.lib')
        Invoke-Tool $delayExe @()
        $delayPe = (Get-PeImports $delayExe) -join "`n"
        if ($delayPe -notmatch '(?m)^\s*Section contains the following delay load imports:\s*\n\s+user32\.dll\s*$' -or
            $delayPe -notmatch '(?m)^\s+[0-9A-Fa-f]+\s+[0-9A-Fa-f]+\s+GetDpiForSystem\s*$' -or
            [regex]::Matches($delayPe, '(?im)^\s+user32\.dll\s*$').Count -ne 1) {
            throw "Unexpected native delay PE imports:`n$delayPe"
        }
    }
}

if ($VerifyFailurePaths) {
    $fixture = Join-Path $outputPath 'fixture'
    New-Item -ItemType Directory -Path $fixture | Out-Null
    $fixtureMetadata = Join-Path $fixture 'fixture.dll'
    $fixtureImports = Join-Path $fixture 'imports'
    Add-Type -Path "$PSScriptRoot\fixture.cs" -OutputAssembly $fixtureMetadata -CompilerOptions '/unsafe'
    & $generatorScript -Generator $Generator -Metadata $fixtureMetadata -Exports "$PSScriptRoot\fixture-exports.txt" `
        -Delay "$PSScriptRoot\fixture-delay.txt" -Output $fixtureImports -Compiler $compiler -Librarian $librarian `
        -DirectCoff:$DirectCoff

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
        '/subsystem:console', '/opt:ref', '/include:WakeByAddressSingle', "/out:$fixtureExe", $fixtureObj) + $fixtureLibraries)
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
