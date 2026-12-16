#include "win32/imports.h"

#if defined(CPPWIN32_NATIVE_DELAY)

extern "C" long __stdcall __HrLoadAllImportsForDll(char const* dll);
extern "C" decltype(&win32::_imports::GetDpiForSystem) __imp_GetDpiForSystem;

int main()
{
    auto const slot = static_cast<decltype(__imp_GetDpiForSystem) volatile*>(&__imp_GetDpiForSystem);
    auto const cold = *slot;
    constexpr auto dll = "user32.dll";
    auto const hr = __HrLoadAllImportsForDll(dll);
    auto const warm = *slot;
    if (hr < 0 || !warm || cold == warm)
    {
        return 1;
    }

    auto const dpi = win32::Windows::Win32::UI::HiDpi::GetDpiForSystem();
    return dpi != 0 && warm == *slot ? 0 : 1;
}

#else

extern "C" void probe_entry()
{
    auto const dpi = win32::Windows::Win32::UI::HiDpi::GetDpiForSystem();
    win32::Windows::Win32::System::Threading::ExitProcess(dpi == 0 ? 1u : 0u);
}

#endif
