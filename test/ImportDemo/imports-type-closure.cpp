#pragma pack(push, 1)
#include "win32/imports.h"
struct caller_pack { char first; int second; };
#pragma pack(pop)
static_assert(sizeof(caller_pack) == 5);

#ifdef CPPWIN32_CLOSURE_FIXTURE

using namespace win32::Fixture;

static_assert(sizeof(SignedWidth) == 2 && sizeof(UnsignedWidth) == 4 && sizeof(EnumResult) == 4);
static_assert(static_cast<short>(SignedWidth::Zero) == 0 && static_cast<unsigned>(UnsignedWidth::Zero) == 0);
static_assert(sizeof(Packed) == 13 && alignof(Packed) == 1 && sizeof(Link_t) == 8);
static_assert(sizeof(PackedKind) == 1 && static_cast<unsigned char>(PackedKind::PackedActive) == 255);

extern "C" void probe_entry() noexcept
{
    static Packed item{};
    static Link_t link{ &item };
    item.Next = &link;
    item.Next->Previous->Kind = PackedKind::PackedActive;
    static int value = 99;
    EnumResult const result = MissingEnum(&value);
    ExitProcess(!IsMissingEnumPresent() && result == EnumResult::Unavailable && value == 0 &&
        GetLastError() == 120 && item.Kind == PackedKind::PackedActive ? 0u : 1u);
}

#else

using namespace win32::Windows::Win32::Storage::FileSystem;
using win32::Windows::Win32::Foundation::FILETIME;
using win32::Windows::Win32::System::Threading::ExitProcess;
using win32::Windows::Win32::System::Com::COINIT;

static_assert(sizeof(FILETIME) == 8 && alignof(FILETIME) == 4);
static_assert(sizeof(WIN32_FIND_DATAA) == 320 && alignof(WIN32_FIND_DATAA) == 4);
static_assert(sizeof(WIN32_FIND_DATAW) == 592 && alignof(WIN32_FIND_DATAW) == 4);
static_assert(sizeof(FINDEX_INFO_LEVELS) == 4 && sizeof(FINDEX_SEARCH_OPS) == 4 && sizeof(FIND_FIRST_EX_FLAGS) == 4);
static_assert(sizeof(FILE_FLAGS_AND_ATTRIBUTES) == 4);
static_assert(static_cast<unsigned>(FILE_FLAGS_AND_ATTRIBUTES::FILE_FLAG_WRITE_THROUGH |
    FILE_FLAGS_AND_ATTRIBUTES::FILE_FLAG_OVERLAPPED) == 0xc0000000u);
static_assert(static_cast<int>(COINIT::COINIT_APARTMENTTHREADED) == 2);

extern "C" void probe_entry() noexcept
{
    static WIN32_FIND_DATAW wide;
    auto const base = reinterpret_cast<char const*>(&wide);
    auto const file_name = reinterpret_cast<char const*>(&wide.cFileName);
    auto const alternate = reinterpret_cast<char const*>(&wide.cAlternateFileName);
    auto const creation = reinterpret_cast<char const*>(&wide.ftCreationTime);
    if (file_name - base != 44 || alternate - base != 564 || creation - base != 4)
    {
        ExitProcess(1);
    }
#ifdef CPPWIN32_CLOSURE_DELAY
    if (!IsFindFirstFileExWPresent())
    {
        ExitProcess(2);
    }
#endif
    void* search = FindFirstFileExW(L"*", FINDEX_INFO_LEVELS::FindExInfoBasic, &wide,
        FINDEX_SEARCH_OPS::FindExSearchNameMatch, nullptr, FIND_FIRST_EX_FLAGS::FIND_FIRST_EX_LARGE_FETCH);
    if (search == reinterpret_cast<void*>(~0ull) || !wide.cFileName[0] || !FindClose(search))
    {
        ExitProcess(3);
    }
    search = FindFirstFileW(L"*", &wide);
    ExitProcess(search != reinterpret_cast<void*>(~0ull) && wide.cFileName[0] && FindClose(search) ? 0u : 4u);
}

#endif
