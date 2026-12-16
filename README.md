# The C++ Windows SDK projection

C++/Win32 (cppwin32) is a standard C++ language projection for Windows SDK APIs. True, the Windows SDK already releases headers that can be consumed from C++, but those headers have some severe historical and compatiblity constraints that hamper C++ developers that wish to enjoy modern language features. Goals include:
- Better compliance with C++ standards, particularly C++17 and newer.
- Eliminating the use of macros for constants, enumerations, and functions, and instead using C++ language constructs that participate in the type system and respect scope.
- Paving the way towards a Windows SDK that can be used with C++ modules.

Another goal under investigation and discussion is to converge this projection with the [C++/WinRT projection](https://github.com/microsoft/cppwinrt/).

## How it works

This projection is similar to [C++/WinRT](https://github.com/microsoft/cppwinrt/) in that it generates projection header files from metadata. Instead of using Windows Runtime metadata, it uses metadata produced by the [Win32 Metadata Project](https://github.com/microsoft/win32metadata/).

This project is still in the early stages and will continue to grow and evolve. Watch for a Nuget package soon.

## Generate x64 import libraries

The selected-import projection emits `win32\imports.h` and COFF libraries from one `.winmd` and a list of qualified API names. Each line in the export list names a public P/Invoke, for example `Windows.Win32.Storage.FileSystem.CreateFile2`. A trailing `*` matches API names with that prefix in the exact namespace, for example `Windows.Win32.Storage.FileSystem.FindFirstFile*`. Matches are emitted once if selectors overlap. An unmatched selector is an error. Blank lines and lines beginning with `#` are ignored. The DLL and exact export spelling come from the metadata. The `-Delay` list uses exact names.

Run `cppwin32\New-ImportLibraries.ps1` with `-Generator`, `-Metadata`, `-Exports`, and a fresh `-Output` directory. The script runs cppwin32 and uses the x64 MSVC librarian (`lib.exe` by default). Pass `-Delay` with a second file listing the selected APIs to resolve on first use. Link the generated `.lib` files and add the output directory to your include path.

Pass `-DirectCoff` to generate the named x64 import libraries directly. The script passes `-coff` to `cppwin32.exe -imports`, which emits deterministic `<dll>.lib` files in [Microsoft COFF format](https://learn.microsoft.com/windows/win32/debug/pe-format#import-library-format) in place of `.def` files. In direct mode, `-Delay` still uses the selected compiler and librarian for `cppwin32-delay.lib`; the eager imports and the delay runtime's bootstrap imports use the direct COFF writer.

```cpp
#include "win32/imports.h"

using namespace win32::Windows::Win32::Storage::FileSystem;
using win32::Windows::Win32::Foundation::CloseHandle;

if (IsCreateFile2Present())
{
    wchar_t path[] = L"NUL";
    auto file = CreateFile2(path, 0x80000000u, 3u, 3u, nullptr);
    if (file != reinterpret_cast<void*>(~0ull))
    {
        CloseHandle(file);
    }
}
```

An optional call uses a generated typed stub rather than a PE `/DELAYLOAD` descriptor. `Is<Name>Present()` and the call share the same lookup, so eager and optional functions can come from the same DLL. The resolver searches System32; Windows can reuse an already-loaded module with the same name. Successful lookups retain a module reference, failed lookups can be retried, and probes preserve the thread's last error. Resolve optional imports outside `DllMain` and other loader-lock paths.

A delay entry with only a name fails fast if called without the export. To return an error instead, add the API's failure convention after its name, for example `Windows.Win32.Storage.FileSystem.CreateFile2 win32-invalid-handle`.

| Convention | Return value | Thread last error |
|---|---|---|
| `hresult` | `E_NOTIMPL` | Preserved |
| `win32-error` | `ERROR_CALL_NOT_IMPLEMENTED` | Preserved |
| `win32-bool` | `FALSE` | `ERROR_CALL_NOT_IMPLEMENTED` |
| `win32-null` | `nullptr` | `ERROR_CALL_NOT_IMPLEMENTED` |
| `win32-invalid-handle` | `INVALID_HANDLE_VALUE` | `ERROR_CALL_NOT_IMPLEMENTED` |

After the convention, list the space-separated, one-based indices of any outputs to clear. Each index must designate an output-only pointer to a single scalar, enum, or pointer result. The configuration declares that single-value contract. The generator rejects const and in/out parameters, buffer annotations, and single pointers to byte, character, void, or opaque types. On fallback, null pointers are skipped and unlisted parameters are unchanged. `Is<Name>Present()` still reports whether the real export resolved.

The selected projection supports Windows x64, named exports, scalar and enum ABI types, simple native typedefs, and pointers to opaque structs. It rejects unsupported or ambiguous signatures and ordinal imports. The legacy namespace headers remain a separate projection.

Pass `-TypeClosure` to `New-ImportLibraries.ps1` or `-type-closure` with `cppwin32.exe -imports` to include reachable C++ struct definitions and scoped enums in their WinMD namespaces. For `Windows.Win32.Storage.FileSystem.FindFirstFile*`, use `win32::Windows::Win32::Storage::FileSystem::WIN32_FIND_DATAW` and pass `FINDEX_INFO_LEVELS::FindExInfoBasic`, `FINDEX_SEARCH_OPS::FindExSearchNameMatch`, and `FIND_FIRST_EX_FLAGS::FIND_FIRST_EX_LARGE_FETCH` from that namespace to `FindFirstFileExW`. The closure includes nested types such as `win32::Windows::Win32::Foundation::FILETIME`. Enum underliers stay fixed, and flag enums support bitwise operators. The switch works with eager and delay-loaded imports.

### Use selected imports from C99

Pass `-C99` to `New-ImportLibraries.ps1` or `-c99` with `cppwin32.exe -imports`. The `win32\imports.h` header declares x64 imports with C linkage and exposes the selected names in the global namespace. The generator rejects collisions among API names, eager export names, presence probes, and opaque type names. Use a fresh output directory for each projection.

The header preserves metadata parameter names when they are valid and unambiguous in C. It uses `<stdint.h>` for fixed-width scalars and enum underliers, and `intptr_t` or `uintptr_t` for pointer-sized integers. Win32 narrow text uses `char` and wide text uses `wchar_t`, so callers can pass `"..."` and `L"..."` literals directly. When the projection emits a wide type, it includes `<wchar.h>` and checks that `wchar_t` is unsigned and 16 bits, as required by the Windows x64 UTF-16 ABI. Numeric scalars and byte buffers keep their fixed-width types. Include the projection without the corresponding SDK declarations.

By default, structs are opaque and enum parameters use their underlying integer types. Pass `-TypeClosure` with `-C99` (or `-type-closure` with `-c99`) to emit the reachable struct definitions, fixed-width enum typedefs, and enum member constants. The struct tag and typedef use the metadata name with leading underscores removed. For example, `Windows.Win32.Storage.FileSystem.FindFirstFile*` brings in `WIN32_FIND_DATAA`, `WIN32_FIND_DATAW`, and `FILETIME`. It also brings in `FINDEX_INFO_LEVELS` and `FINDEX_SEARCH_OPS`, so you can pass `FindExInfoBasic` and `FindExSearchNameMatch` to `FindFirstFileExW`.

The type closure follows field types and explicit, ABI-compatible enum associations in metadata. Struct definitions preserve sequential field order, fixed-size arrays, and supported packing. Unsupported layouts, including explicit field offsets, fail generation. Parameters declared as `void*` stay untyped, and unassociated SDK constants stay out of the header.

`-DirectCoff` and `-Delay` work with either header. Optional APIs retain `Is<Name>Present()` and their configured fallback behavior. The script compiles the private delay stubs as C++17 with the compiler's standard headers; consumer code does not need `windows.h`.

To implement your own metadata-defined APIs, define `CPPWIN32_C99_API` as
`__declspec(dllexport)` before including the C99 projection. It defaults to
`__declspec(dllimport)` and applies to eager declarations. The
[metadata round-trip sample](samples/MetadataRoundTrip/README.md) scrapes a
hand-authored header into WinMD, projects a C++ client and direct COFF archive,
and implements the same ABI as a C DLL.

### Prefer generated libraries in MSBuild

Set `CppWin32ImportLibrariesDir` to the generated library directory and import [`cppwin32\CppWin32.ImportLibraries.targets`](cppwin32/CppWin32.ImportLibraries.targets) after `Microsoft.Cpp.targets` in your `.vcxproj`. Adjust the import path for your checkout:

```xml
<PropertyGroup Condition="'$(Platform)' == 'x64'">
  <CppWin32ImportLibrariesDir>generated\imports</CppWin32ImportLibrariesDir>
</PropertyGroup>
<Import Project="$(VCTargetsPath)\Microsoft.Cpp.targets" />
<Import Project="..\cppwin32\CppWin32.ImportLibraries.targets" />
```

Relative library directories resolve from the `.vcxproj` directory. Before linking, the target prepends the full paths of the `.lib` files directly in that directory to `Link.AdditionalDependencies`. The original dependencies keep their order and resolve symbols the generated archives do not supply. An unset property leaves the link unchanged. A configured directory must exist and contain at least one `.lib` when the project links.

Run the VC++ link-order probe from a VS 2022 x64 Developer PowerShell with a built generator and the restored `Windows.Win32.winmd` from `test\ImportDemo\packages.config`. Use a fresh output directory:

```powershell
.\test\ImportDemo\Test-MsbuildLinkOrder.ps1 -Generator $cppwin32 -Metadata $winmd `
    -Output .\build\msbuild-link-order
```

### Build the demo

Build `cppwin32\cppwin32.sln`, then run:

```powershell
$vcTools = Split-Path (Get-Command cl.exe).Source
.\test\ImportDemo\Build-Demo.ps1 -Generator $cppwin32 -VcTools $vcTools `
    -Output .\build\import-demo
```

Set `$cppwin32` to the built executable and run the script in an x64 Developer PowerShell with `nuget.exe` on `PATH`. The script restores the two pinned packages in `test\ImportDemo\packages.config`. `Microsoft.Windows.SDK.Win32Metadata` supplies `Windows.Win32.winmd`; `Microsoft.Windows.SDK.BuildTools` supplies `rc.exe`. The compiler, linker and librarian come from the C++ toolchain. Pass `-LlvmTools <path-to-LLVM-bin>` to compile with clang-cl and link with lld-link. The demo has an explicit entry point and uses the generated header, resource and archives without Windows SDK headers, prebuilt SDK import libraries or a CRT.

Run with `-VerifyFailurePaths` in PowerShell 7 to build the fixture. The fixture checks aliases, last-error preservation, and fallbacks for unavailable exports and DLLs, including a DLL with the requested name alongside the executable.

Pass `-DirectCoff` to check reproducible libraries and eager PE imports from the generated archives. With MSVC, this also checks native `/DELAYLOAD:user32.dll` and verifies that the delay helper patches the import slot. Combine `-DirectCoff` and `-VerifyFailurePaths` to also exercise an archive with a long DLL name.

### Run the projection tests

[Projection CI](.github/workflows/projection-ci.yml) runs the Windows x64 suites on pull requests. The legacy namespace smoke checks the bundled `test\Windows.Win32.winmd` for expected headers and types. The import suites build, run, and inspect the demo and fallback fixture with MSVC and LLVM. `MsbuildLinkOrder` checks generated archive precedence, SDK fallback, unset behavior, and invalid directories.

The C99 suites compile the same probe with MSVC C11 and strict Clang C99. They cover default and type-closure headers, ABI layouts, named enum constants, eager and delay-loaded calls, and unsupported input diagnostics. The C++ type-closure suites use MSVC and Clang C++17 to check namespaced layouts and enums, eager and delay-loaded calls, and that type closure leaves the generated archives unchanged.

Find each suite in the pull request's Actions run. The `projection-diagnostics` artifact includes build logs and PE import listings, with separate directories for `msbuild-link-order` and each C99 and C++ type-closure suite.

To run the same suites locally, use PowerShell 7, Visual Studio 2022 with the x64 C++ tools and Windows SDK, and LLVM installed under `%ProgramFiles%\LLVM`. Start with a fresh output directory and pass the directory containing the restored packages pinned in `test\ImportDemo\packages.config`:

```powershell
$output = Join-Path $PWD 'build\projection-tests'
.\test\Invoke-ProjectionTests.ps1 -Suite Build -Output $output
.\test\Invoke-ProjectionTests.ps1 -Suite LegacyNamespace -Output $output
.\test\Invoke-ProjectionTests.ps1 -Suite ImportsMSVC -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite ImportsLLVM -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite MsbuildLinkOrder -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite C99MSVC -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite C99LLVM -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite CppTypeClosureMSVC -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite CppTypeClosureLLVM -Output $output -Packages $packages
.\test\Invoke-ProjectionTests.ps1 -Suite MetadataRoundTrip -Output $output
```

`$packages` is the package directory; omit `-Packages` when the packages are already in `$output\packages`. The runner builds the generator with v143 at `$output\generator\cppwin32.exe` and keeps diagnostics under `$output\diagnostics`.

`MetadataRoundTrip` additionally requires x64 .NET SDK 10.0.405 and restores its
own pinned metadata-authoring packages. It does not use `$packages`; see the
[sample prerequisites and evidence](samples/MetadataRoundTrip/README.md).

## Contributing

This project welcomes contributions and suggestions.  Most contributions require you to agree to a
Contributor License Agreement (CLA) declaring that you have the right to, and actually do, grant us
the rights to use your contribution. For details, visit https://cla.opensource.microsoft.com.

When you submit a pull request, a CLA bot will automatically determine whether you need to provide
a CLA and decorate the PR appropriately (e.g., status check, comment). Simply follow the instructions
provided by the bot. You will only need to do this once across all repos using our CLA.

This project has adopted the [Microsoft Open Source Code of Conduct](https://opensource.microsoft.com/codeofconduct/).
For more information see the [Code of Conduct FAQ](https://opensource.microsoft.com/codeofconduct/faq/) or
contact [opencode@microsoft.com](mailto:opencode@microsoft.com) with any additional questions or comments.

## Trademarks

This project may contain trademarks or logos for projects, products, or services. Authorized use of Microsoft 
trademarks or logos is subject to and must follow 
[Microsoft's Trademark & Brand Guidelines](https://www.microsoft.com/en-us/legal/intellectualproperty/trademarks/usage/general).
Use of Microsoft trademarks or logos in modified versions of this project must not cause confusion or imply Microsoft sponsorship.
Any use of third-party trademarks or logos are subject to those third-party's policies.
