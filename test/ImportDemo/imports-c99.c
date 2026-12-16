#include "win32/imports.h"

#if defined(CPPWIN32_NATIVE_DELAY)

long __stdcall __HrLoadAllImportsForDll(const char* dll);
extern uint32_t (__stdcall* __imp_GetDpiForSystem)(void);

int main(void)
{
    uint32_t (__stdcall* volatile* slot)(void) = &__imp_GetDpiForSystem;
    uint32_t (__stdcall* cold)(void) = *slot;
    long result = __HrLoadAllImportsForDll("user32.dll");
    uint32_t (__stdcall* warm)(void) = *slot;
    return result < 0 || !warm || cold == warm || GetDpiForSystem() == 0 || warm != *slot;
}

#elif defined(CPPWIN32_FIXTURE)

typedef int16_t (__stdcall* width_signature)(int8_t, uint8_t, int16_t, uint16_t,
    int32_t, uint32_t, int64_t, uint64_t, intptr_t, uintptr_t);
typedef char check_widths[sizeof(1 ? &Widths : (width_signature)0) ? 1 : -1];

void probe_entry(void)
{
    const uint32_t marker = UINT32_C(0x1234);
    uint32_t value = 99, state = 31, untouched = 41;
    uint32_t* address = &state;
    int32_t bool_value = 99;

    SetLastError(marker);
    if (IsMissingExportPresent() || IsMissingModulePresent() || !IsScalePresent() || !IsYieldPresent() ||
        GetLastError() != marker || Scale(-25, 3, 5) != -15 || ProcessId() == 0)
    {
        ExitProcess(1);
    }
    if (MissingModule(&value) != 120 || value != 0 || GetLastError() != marker)
    {
        ExitProcess(2);
    }
    value = 99;
    if (MissingHResult(&value, &state, &untouched, &address) != -INT32_C(2147467263) ||
        value != 0 || state != 31 || untouched != 41 || address != 0 || GetLastError() != marker)
    {
        ExitProcess(3);
    }
    if (MissingBool(0) != 0 || MissingBool(&bool_value) != 0 || bool_value != 0 || GetLastError() != 120)
    {
        ExitProcess(4);
    }
    SetLastError(marker);
    if (MissingPointer() != 0 || GetLastError() != 120)
    {
        ExitProcess(5);
    }
    SetLastError(marker);
    if (MissingHandle() != (void*)UINTPTR_MAX || GetLastError() != 120)
    {
        ExitProcess(6);
    }
    Yield(0);
    WakeAddress(&value);
    ExitProcess(0);
}

#else

typedef int32_t (__stdcall* close_signature)(void*);
typedef void* (__stdcall* create_signature)(const uint16_t*, uint32_t, uint32_t, uint32_t,
    CREATEFILE2_EXTENDED_PARAMETERS_t*);
typedef void* (__stdcall* create_tag_signature)(const uint16_t*, uint32_t, uint32_t, uint32_t,
    struct CREATEFILE2_EXTENDED_PARAMETERS_t*);
typedef char check_close[sizeof(1 ? &CloseHandle : (close_signature)0) ? 1 : -1];
typedef char check_create[sizeof(1 ? &CreateFile2 : (create_signature)0) ? 1 : -1];
typedef char check_create_tag[sizeof(1 ? &CreateFile2 : (create_tag_signature)0) ? 1 : -1];

void probe_entry(void)
{
    static const uint16_t device[] = { 'N', 'U', 'L', 0 };
    void* file;
#if defined(CPPWIN32_OPTIONAL)
    SetLastError(1234);
    if (!IsCreateFile2Present() || !IsGetDpiForSystemPresent() || GetLastError() != 1234)
    {
        ExitProcess(1);
    }
#endif
    file = CreateFile2(device, UINT32_C(0x80000000), 3, 3, 0);
    if (file == (void*)UINTPTR_MAX || !CloseHandle(file))
    {
        ExitProcess(2);
    }
    ExitProcess(GetDpiForSystem() ? 0 : 3);
}

#endif
