#pragma once

namespace cppwin32::coff
{
    template <typename T>
    static void append_record(std::string& bytes, T const& record)
    {
        bytes.append(reinterpret_cast<char const*>(&record), sizeof(record));
    }

    static void append_name(std::string& bytes, std::string_view name)
    {
        bytes.append(name);
        bytes.push_back('\0');
    }

    static DWORD offset32(std::uint64_t value)
    {
        if (value > (std::numeric_limits<DWORD>::max)())
        {
            throw_invalid("COFF import library exceeds the 32-bit format limit");
        }
        return static_cast<DWORD>(value);
    }

    struct section
    {
        std::string_view name;
        DWORD alignment;
        std::string_view data;
        std::initializer_list<IMAGE_RELOCATION> relocations;
    };

    struct symbol
    {
        std::string_view name;
        SHORT section_number;
        BYTE storage_class{ IMAGE_SYM_CLASS_EXTERNAL };
        DWORD value{};
    };

    constexpr DWORD import_data = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;

    static std::string object(std::initializer_list<section> sections, std::initializer_list<symbol> symbols)
    {
        static_assert(sizeof(IMAGE_FILE_HEADER) == 20 && sizeof(IMAGE_SECTION_HEADER) == 40 &&
            sizeof(IMAGE_RELOCATION) == 10 && sizeof(IMAGE_SYMBOL) == 18);
        IMAGE_FILE_HEADER header{};
        header.Machine = IMAGE_FILE_MACHINE_AMD64;
        header.NumberOfSections = static_cast<WORD>(sections.size());
        header.NumberOfSymbols = offset32(symbols.size());

        std::string section_headers, contents;
        auto const data_start = sizeof(header) + sections.size() * sizeof(IMAGE_SECTION_HEADER);
        for (auto const& s : sections)
        {
            IMAGE_SECTION_HEADER entry{};
            std::copy(s.name.begin(), s.name.end(), entry.Name);
            entry.Characteristics = import_data | s.alignment;
            entry.PointerToRawData = offset32(data_start + contents.size());
            entry.SizeOfRawData = offset32(s.data.size());
            contents.append(s.data);
            if (s.relocations.size() != 0)
            {
                entry.PointerToRelocations = offset32(data_start + contents.size());
                entry.NumberOfRelocations = static_cast<WORD>(s.relocations.size());
                for (auto const& relocation : s.relocations)
                {
                    append_record(contents, relocation);
                }
            }
            append_record(section_headers, entry);
        }

        header.PointerToSymbolTable = offset32(data_start + contents.size());
        std::string result;
        append_record(result, header);
        result += section_headers;
        result += contents;
        std::string strings;
        for (auto const& s : symbols)
        {
            IMAGE_SYMBOL entry{};
            if (s.name.size() <= sizeof(entry.N.ShortName))
            {
                std::copy(s.name.begin(), s.name.end(), entry.N.ShortName);
            }
            else
            {
                entry.N.Name.Long = offset32(sizeof(DWORD) + strings.size());
                append_name(strings, s.name);
            }
            entry.Value = s.value;
            entry.SectionNumber = s.section_number;
            entry.StorageClass = s.storage_class;
            append_record(result, entry);
        }
        append_record(result, offset32(sizeof(DWORD) + strings.size()));
        result += strings;
        return result;
    }

    static IMAGE_RELOCATION descriptor_relocation(DWORD field, DWORD target)
    {
        IMAGE_RELOCATION relocation{};
        relocation.VirtualAddress = field;
        relocation.SymbolTableIndex = target;
        relocation.Type = IMAGE_REL_AMD64_ADDR32NB;
        return relocation;
    }

    static std::string short_import(std::string_view dll, std::string_view name)
    {
        static_assert(sizeof(IMPORT_OBJECT_HEADER) == 20);
        IMPORT_OBJECT_HEADER header{};
        header.Sig2 = IMPORT_OBJECT_HDR_SIG2;
        header.Machine = IMAGE_FILE_MACHINE_AMD64;
        header.SizeOfData = offset32(name.size() + dll.size() + 2);
        header.Type = IMPORT_OBJECT_CODE;
        header.NameType = IMPORT_OBJECT_NAME;
        std::string result;
        append_record(result, header);
        append_name(result, name);
        append_name(result, dll);
        return result;
    }

    struct archive_member
    {
        std::string data;
        std::vector<std::string> symbols;
    };

    static void write_member(std::ofstream& output, std::string_view name, std::string const& data)
    {
        std::string header;
        auto const field = [&](std::string_view value, std::size_t width)
        {
            header.append(value);
            header.append(width - value.size(), ' ');
        };
        field(name, 16);
        field("0", 12);
        field("", 6);
        field("", 6);
        field("0", 8);
        field(std::to_string(data.size()), 10);
        output << header << IMAGE_ARCHIVE_END << data;
        if (data.size() % 2 != 0)
        {
            output << IMAGE_ARCHIVE_PAD;
        }
    }

    static std::uint64_t member_size(std::uint64_t data_size)
    {
        return IMAGE_SIZEOF_ARCHIVE_MEMBER_HDR + data_size + data_size % 2;
    }

    static void write_library(std::filesystem::path const& path, std::string const& dll,
        std::set<std::string_view> const& exports)
    {
        constexpr std::size_t special_members = 3;
        if (exports.size() > (std::numeric_limits<WORD>::max)() - special_members)
        {
            throw_invalid("Too many members in COFF import library for ", dll);
        }
        auto const stem = dll.substr(0, dll.size() - 4);
        auto const descriptor = "__IMPORT_DESCRIPTOR_" + stem;
        std::string const null_descriptor = "__NULL_IMPORT_DESCRIPTOR";
        auto const null_thunk = '\x7f' + stem + "_NULL_THUNK_DATA";
        std::string const descriptor_data(sizeof(IMAGE_IMPORT_DESCRIPTOR), '\0');
        std::string const thunk_data(sizeof(IMAGE_THUNK_DATA64), '\0');
        auto dll_data = dll;
        dll_data.append(2 - dll_data.size() % 2, '\0');

        // The linker supplies .idata$4 and .idata$5 when it expands the short imports.
        std::vector<archive_member> members{
            { object({ { ".idata$2", IMAGE_SCN_ALIGN_4BYTES, descriptor_data, {
                descriptor_relocation(offsetof(IMAGE_IMPORT_DESCRIPTOR, Name), 2),
                descriptor_relocation(offsetof(IMAGE_IMPORT_DESCRIPTOR, OriginalFirstThunk), 3),
                descriptor_relocation(offsetof(IMAGE_IMPORT_DESCRIPTOR, FirstThunk), 4) } },
                { ".idata$6", IMAGE_SCN_ALIGN_2BYTES, dll_data, {} } },
                { { descriptor, 1 }, { ".idata$2", 1, IMAGE_SYM_CLASS_SECTION, import_data },
                    { ".idata$6", 2, IMAGE_SYM_CLASS_STATIC },
                    { ".idata$4", IMAGE_SYM_UNDEFINED, IMAGE_SYM_CLASS_SECTION, import_data },
                    { ".idata$5", IMAGE_SYM_UNDEFINED, IMAGE_SYM_CLASS_SECTION, import_data },
                    { null_descriptor, IMAGE_SYM_UNDEFINED }, { null_thunk, IMAGE_SYM_UNDEFINED } }),
                { descriptor } },
            { object({ { ".idata$3", IMAGE_SCN_ALIGN_4BYTES, descriptor_data, {} } }, { { null_descriptor, 1 } }),
                { null_descriptor } },
            { object({ { ".idata$5", IMAGE_SCN_ALIGN_8BYTES, thunk_data, {} },
                { ".idata$4", IMAGE_SCN_ALIGN_8BYTES, thunk_data, {} } }, { { null_thunk, 1 } }), { null_thunk } },
        };
        members.reserve(special_members + exports.size());
        for (auto name : exports)
        {
            members.push_back({ short_import(dll, name), { std::string{ name }, "__imp_" + std::string{ name } } });
        }

        std::string long_names;
        auto member_name = dll + '/';
        if (member_name.size() > 16)
        {
            append_name(long_names, dll);
            member_name = "/0";
        }

        std::map<std::string_view, WORD> index;
        std::uint64_t name_bytes = 0;
        for (std::size_t i = 0; i < members.size(); ++i)
        {
            for (auto const& name : members[i].symbols)
            {
                if (!index.emplace(name, static_cast<WORD>(i + 1)).second)
                {
                    throw_invalid("Duplicate archive symbol in ", dll, ": ", name);
                }
                name_bytes += name.size() + 1;
            }
        }

        // The first linker member uses big-endian offsets in member order. The second
        // uses little-endian offsets and one-based member indices in symbol-name order.
        auto offset = IMAGE_ARCHIVE_START_SIZE +
            member_size(sizeof(DWORD) * (1 + index.size()) + name_bytes) +
            member_size(sizeof(DWORD) * (2 + members.size()) + sizeof(WORD) * index.size() + name_bytes);
        if (!long_names.empty())
        {
            offset += member_size(long_names.size());
        }
        std::string first, second, first_names;
        append_record(first, _byteswap_ulong(offset32(index.size())));
        append_record(second, offset32(members.size()));
        for (auto const& member : members)
        {
            auto const location = offset32(offset);
            append_record(second, location);
            for (auto const& name : member.symbols)
            {
                append_record(first, _byteswap_ulong(location));
                append_name(first_names, name);
            }
            offset += member_size(member.data.size());
        }
        offset32(offset);
        first += first_names;
        append_record(second, offset32(index.size()));
        for (auto const& [name, member] : index)
        {
            append_record(second, member);
        }
        for (auto const& [name, member] : index)
        {
            append_name(second, name);
        }

        std::ofstream output;
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output.open(path, std::ios::binary);
        output << IMAGE_ARCHIVE_START;
        write_member(output, "/", first);
        write_member(output, "/", second);
        if (!long_names.empty())
        {
            write_member(output, "//", long_names);
        }
        for (auto const& member : members)
        {
            write_member(output, member_name, member.data);
        }
        output.close();
    }
}
