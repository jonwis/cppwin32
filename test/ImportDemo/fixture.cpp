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
    ExitProcess(0);
}

#endif
