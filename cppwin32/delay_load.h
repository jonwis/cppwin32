#pragma once

namespace win32_imports
{
    inline constexpr int not_implemented_hresult = -2147467263;
    inline constexpr unsigned int call_not_implemented = 120;

    void* resolve(void* volatile& slot, wchar_t const* dll, char const* entry) noexcept;
    void set_not_implemented_error() noexcept;
    [[noreturn]] void unavailable() noexcept;
}
