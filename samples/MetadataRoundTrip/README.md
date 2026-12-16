# Header-to-metadata round-trip

This x64 sample defines a bounded integer accumulator in a hand-authored Win32
header, scrapes it into WinMD, and builds a C++ client and a C DLL from that
metadata. `RoundTrip.h` is the only authored ABI declaration.

## Build and run

Use Windows, PowerShell 7, Visual Studio 2022 with the v143 x64 C++ tools and
Windows SDK, LLVM (`clang.exe` and `lld-link.exe` under
`C:\Program Files\LLVM\bin`), and the **x64 .NET SDK 10.0.405**.
The metadata authoring package contains an x64 native Clang scraper, so select
an x64 .NET host even on ARM64 Windows.

From the repository root:

```powershell
$output = "$env:TEMP\cppwin32-roundtrip"
.\test\Invoke-ProjectionTests.ps1 -Suite Build -Output $output
.\test\Invoke-ProjectionTests.ps1 -Suite MetadataRoundTrip -Output $output
```

For a side-by-side .NET installation, pass
`-DotNet 'C:\tools\dotnet-x64\dotnet.exe'` to the second command.
The sample requires a fresh `$output\metadata-roundtrip` directory.
The test runner initializes the Visual Studio x64 environment.

The metadata project pins
[`Microsoft.Windows.WinmdGenerator` 0.71.45-preview](https://www.nuget.org/packages/Microsoft.Windows.WinmdGenerator/0.71.45-preview)
and downloads `NETStandard.Library.Ref` 2.1.0 for the emitter's reference
assembly. `dotnet build` restores both through your configured NuGet sources.
On Microsoft-managed machines, configure your approved Azure Artifacts feed
or workstation CFS proxy before restoring. CI installs the pinned x64 .NET SDK
with `actions/setup-dotnet`; an isolated local installation can use Microsoft's
[`dotnet-install.ps1`](https://learn.microsoft.com/dotnet/core/tools/dotnet-install-script)
with `-Version 10.0.405 -Architecture x64 -InstallDir C:\tools\dotnet-x64`.

## Projects and contract

`metadata\Metadata.proj` uses the official win32metadata authoring SDK's
ClangSharp scraper and `ClangSharpSourceToWinmd` emitter. Its partition traverses
`metadata\RoundTrip.h`, including its SAL annotations, enum, structure and two
named functions. `settings.rsp` maps both functions to
`cppwin32-roundtrip.dll`, so scraping needs no prebuilt DLL or import library.
The generated C# is an intermediate output of the scraper; no WinMD or mirror
declarations are checked in.

`consumer\Client.vcxproj` accepts `Metadata` and `Generator` paths, projects
C++ declarations with recursive type closure, and writes the direct COFF
archive. Compilation uses `/X` and only the generated include directory.
Linking uses `/NODEFAULTLIB` and only the projected
`cppwin32-roundtrip.dll.lib`. The client has no original-header or SDK-header
dependency, CRT, or dependency on the producer's linker-generated library.

`producer\Producer.vcxproj` independently projects C99 declarations from the
same WinMD and implements them in `producer\roundtrip.c`. Defining
`CPPWIN32_C99_API` as `__declspec(dllexport)` before including the projection
exports the two functions. The default generated declaration remains
`__declspec(dllimport)` for consumers. MSVC compiles the source as C11; the
second build uses Clang with `-std=c99 -pedantic-errors -Werror`.

`RoundTripInitialize` sets an inclusive range, initial value and zero update
count. `RoundTripApply` adds or multiplies using a 64-bit intermediate and
increments the count. Both return 0 on success and 1 for invalid arguments.
Apply returns 2 for an out-of-range result and 3 when the update count is
exhausted. Failed calls leave state unchanged. The client checks successful
operations, range rejection, invalid operations and pointers, arithmetic
overflow, and exhausted counts against both DLL builds.

## Evidence

`MetadataRoundTrip` is a named Projection CI suite. It regenerates WinMD,
builds both projects, runs the client against the MSVC and strict C99 DLLs,
and asserts that the DLLs export exactly `RoundTripInitialize` and
`RoundTripApply`. It also asserts that the client imports exactly those names
from the sample DLL, with no delay imports or other DLL dependencies.

`$output\diagnostics\MetadataRoundTrip` contains metadata and MSBuild logs,
compiler include traces, linker archive searches, and `dumpbin` export/import
listings. Projection CI uploads these with its other diagnostics.

See the upstream [metadata specification](https://github.com/microsoft/win32metadata/blob/main/docs/spec.md)
and [authoring SDK sample](https://github.com/microsoft/win32metadata/blob/c10005dc7454743f0e66fc79ef6be7f511e36c4f/sources/GeneratorSdk/samples/DWriteCoreSample/DWriteCoreSample.proj).
