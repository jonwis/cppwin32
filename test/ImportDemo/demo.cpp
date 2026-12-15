#include "win32/imports.h"

extern "C" void demo_entry()
{
    using namespace win32::Windows::Win32::Foundation;
    using namespace win32::Windows::Win32::Storage::FileSystem;
    using namespace win32::Windows::Win32::System::Threading;
    using namespace win32::Windows::Win32::UI::HiDpi;

    constexpr auto marker = 0x1234u;
    SetLastError(marker);
    if (!IsCreateFile2Present() || GetLastError() != marker)
    {
        ExitProcess(1);
    }

    static wchar_t path[] = L"NUL";
    constexpr auto generic_read = 0x80000000u;
    constexpr auto share_read_write = 3u;
    constexpr auto open_existing = 3u;
    auto const handle = CreateFile2(path, generic_read, share_read_write, open_existing, nullptr);
    if (handle == reinterpret_cast<void*>(~0ull) || !CloseHandle(handle))
    {
        ExitProcess(2);
    }

    SetLastError(marker);
    auto const dpi_available = IsGetDpiForSystemPresent();
    if (GetLastError() != marker || (dpi_available && GetDpiForSystem() == 0))
    {
        ExitProcess(3);
    }
    ExitProcess(0);
}
