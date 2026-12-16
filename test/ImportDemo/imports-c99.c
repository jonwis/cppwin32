#if defined(CPPWIN32_RECURSIVE) || defined(CPPWIN32_PACKED)
#include <stddef.h>
#pragma pack(push, 1)
#endif

#include "win32/imports.h"

#if defined(CPPWIN32_RECURSIVE) || defined(CPPWIN32_PACKED)
struct enclosing_pack { uint8_t first; uint32_t second; };
#pragma pack(pop)
typedef char check_restored_pack[offsetof(struct enclosing_pack, second) == 1 ? 1 : -1];
#endif

#if defined(CPPWIN32_RECURSIVE)

typedef char check_filetime[sizeof(FILETIME_t) == 8 && offsetof(FILETIME_t, dwHighDateTime) == 4 ? 1 : -1];
typedef char check_find_w[sizeof(WIN32_FIND_DATAW_t) == 592 &&
    offsetof(WIN32_FIND_DATAW_t, ftCreationTime) == 4 &&
    offsetof(WIN32_FIND_DATAW_t, nFileSizeLow) == 32 &&
    offsetof(WIN32_FIND_DATAW_t, cFileName) == 44 &&
    offsetof(WIN32_FIND_DATAW_t, cAlternateFileName) == 564 &&
    sizeof(((WIN32_FIND_DATAW_t*)0)->cFileName[0]) == 2 ? 1 : -1];
typedef char check_find_a[sizeof(WIN32_FIND_DATAA_t) == 320 &&
    offsetof(WIN32_FIND_DATAA_t, cFileName) == 44 &&
    offsetof(WIN32_FIND_DATAA_t, cAlternateFileName) == 304 &&
    sizeof(((WIN32_FIND_DATAA_t*)0)->cFileName[0]) == 1 ? 1 : -1];
typedef int32_t (__stdcall* key_state_signature)(uint8_t*);
typedef char check_key_state[sizeof(1 ? &GetKeyboardState : (key_state_signature)0) ? 1 : -1];

void probe_entry(void)
{
    static WIN32_FIND_DATAW_t wide;
    static WIN32_FIND_DATAA_t narrow;
    static uint16_t character_type;
    void* wide_search = FindFirstFileW(L"*", &wide);
    void* narrow_search = FindFirstFileA("*", &narrow);
    if (wide_search == (void*)UINTPTR_MAX || narrow_search == (void*)UINTPTR_MAX ||
        !wide.cFileName[0] || !narrow.cFileName[0] ||
        !GetStringTypeW(1, L"A", 1, &character_type) || !(character_type & 1u) ||
        !FindClose(wide_search) || !FindClose(narrow_search))
    {
        ExitProcess(1);
    }
    ExitProcess(0);
}

#elif defined(CPPWIN32_PACKED)

typedef char check_pack[sizeof(Packed_t) == 13 && offsetof(Packed_t, Value) == 1 &&
    offsetof(Packed_t, Next) == 5 && sizeof(Link_t) == 8 ? 1 : -1];

void probe_entry(void)
{
    static Packed_t item;
    static Link_t link;
    item.Next = &link;
    link.Previous = &item;
    item.Next->Previous->Value.Value = 7;
    ExitProcess(item.Value.Value == 7 ? 0 : 1);
}

#elif defined(CPPWIN32_NATIVE_DELAY)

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
typedef void* (__stdcall* create_signature)(const wchar_t*, uint32_t, uint32_t, uint32_t,
    CREATEFILE2_EXTENDED_PARAMETERS_t*);
typedef void* (__stdcall* create_tag_signature)(const wchar_t*, uint32_t, uint32_t, uint32_t,
    struct CREATEFILE2_EXTENDED_PARAMETERS_t*);
typedef char check_close[sizeof(1 ? &CloseHandle : (close_signature)0) ? 1 : -1];
typedef char check_create[sizeof(1 ? &CreateFile2 : (create_signature)0) ? 1 : -1];
typedef char check_create_tag[sizeof(1 ? &CreateFile2 : (create_tag_signature)0) ? 1 : -1];

void probe_entry(void)
{
    void* file;
#if defined(CPPWIN32_OPTIONAL)
    SetLastError(1234);
    if (!IsCreateFile2Present() || !IsGetDpiForSystemPresent() || GetLastError() != 1234)
    {
        ExitProcess(1);
    }
#endif
    file = CreateFile2(L"NUL", UINT32_C(0x80000000), 3, 3, 0);
    if (file == (void*)UINTPTR_MAX || !CloseHandle(file))
    {
        ExitProcess(2);
    }
    ExitProcess(GetDpiForSystem() ? 0 : 3);
}

#endif
