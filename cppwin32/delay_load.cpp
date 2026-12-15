#include "delay_load.h"

#if !defined(_M_X64) || defined(_M_ARM64EC) || defined(_M_HYBRID)
#error The cppwin32 delay-load runtime requires Windows x64.
#endif

extern "C"
{
    using farproc = long long (__stdcall*)();
    __declspec(dllimport) void* __stdcall LoadLibraryExW(wchar_t const*, void*, unsigned int) noexcept;
    __declspec(dllimport) farproc __stdcall GetProcAddress(void*, char const*) noexcept;
    __declspec(dllimport) int __stdcall FreeLibrary(void*) noexcept;
    __declspec(dllimport) unsigned int __stdcall GetLastError() noexcept;
    __declspec(dllimport) void __stdcall SetLastError(unsigned int) noexcept;

    void* _InterlockedCompareExchangePointer(void* volatile*, void*, void*);
    void __fastfail(unsigned int);
}

#pragma intrinsic(_InterlockedCompareExchangePointer, __fastfail)

namespace win32_imports
{
    void* resolve(void* volatile& slot, wchar_t const* dll, char const* entry) noexcept
    {
        if (auto address = _InterlockedCompareExchangePointer(&slot, nullptr, nullptr))
        {
            return address;
        }

        constexpr unsigned int load_library_search_system32 = 0x00000800;
        auto const saved_error = GetLastError();
        void* address{};
        if (auto const module = LoadLibraryExW(dll, nullptr, load_library_search_system32))
        {
            address = reinterpret_cast<void*>(GetProcAddress(module, entry));
            auto const prior = address ? _InterlockedCompareExchangePointer(&slot, address, nullptr) : nullptr;

            // The thread that publishes the target keeps the module reference.
            if (!address || prior)
            {
                FreeLibrary(module);
            }
            if (prior)
            {
                address = prior;
            }
        }
        SetLastError(saved_error);
        return address;
    }

    void set_not_implemented_error() noexcept
    {
        SetLastError(call_not_implemented);
    }

    [[noreturn]] void unavailable() noexcept
    {
        constexpr unsigned int fast_fail_fatal_app_exit = 7;
        __fastfail(fast_fail_fatal_app_exit);
    }
}
