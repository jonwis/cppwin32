#if defined(CPPWIN32_DECOY)

extern "C" __declspec(dllexport) unsigned int Probe() noexcept { return 1; }

#else

#include "win32/imports.h"

extern "C" void fixture_entry()
{
    using namespace win32::Fixture;

    constexpr auto marker = 0x1234u;
    SetLastError(marker);
    if (IsMissingExportPresent() || GetLastError() != marker)
    {
        ExitProcess(1);
    }
    if (IsMissingModulePresent() || GetLastError() != marker)
    {
        ExitProcess(2);
    }
    if (Scale(25, 3, 5) != 15 || GetLastError() != marker)
    {
        ExitProcess(3);
    }
    if (!IsScalePresent() || GetLastError() != marker || ProcessId() == 0)
    {
        ExitProcess(4);
    }
    constexpr auto not_implemented = 120u;
    static unsigned int value = 99, state = 31, untouched = 41;
    static auto address = &state;
    if (MissingModule(&value) != not_implemented || value != 0 || GetLastError() != marker)
    {
        ExitProcess(5);
    }
    value = 99;
    if (MissingHResult(&value, &state, &untouched, &address) != -2147467263 ||
        value != 0 || state != 31 || untouched != 41 || address != nullptr || GetLastError() != marker ||
        IsMissingHResultPresent())
    {
        ExitProcess(6);
    }
    static int bool_value = 99;
    if (MissingBool(nullptr) != 0 || MissingBool(&bool_value) != 0 || bool_value != 0 ||
        GetLastError() != not_implemented || IsMissingBoolPresent())
    {
        ExitProcess(7);
    }
    SetLastError(marker);
    if (MissingPointer() != nullptr || GetLastError() != not_implemented)
    {
        ExitProcess(8);
    }
    SetLastError(marker);
    if (MissingHandle() != reinterpret_cast<void*>(~0ull) || GetLastError() != not_implemented)
    {
        ExitProcess(9);
    }
    WakeByAddressSingle(&value);
    ExitProcess(0);
}

#endif
