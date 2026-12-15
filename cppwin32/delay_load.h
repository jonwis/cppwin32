#pragma once

namespace win32_imports
{
    void* resolve(void* volatile& slot, wchar_t const* dll, char const* entry) noexcept;
    [[noreturn]] void unavailable() noexcept;
}
