#pragma once

#include <charconv>
#include "coff_import_library.h"

namespace cppwin32
{
    inline constexpr std::string_view import_metadata_namespace = "Windows.Win32.Foundation.Metadata";

    inline constexpr std::string_view loader_exports[]{
        "FreeLibrary", "GetLastError", "GetProcAddress", "LoadLibraryExW", "SetLastError",
    };

    static bool import_identifier(std::string_view name)
    {
        auto const letter = [](char c) { return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || c == '_'; };
        return !name.empty() && letter(name.front()) && std::all_of(name.begin() + 1, name.end(),
            [&](char c) { return letter(c) || ('0' <= c && c <= '9'); });
    }

    static bool import_namespace(std::string_view name)
    {
        for (auto dot = name.find('.'); dot != name.npos; dot = name.find('.'))
        {
            if (!import_identifier(name.substr(0, dot)))
            {
                return false;
            }
            name.remove_prefix(dot + 1);
        }
        return import_identifier(name);
    }

    enum class import_fallback
    {
        fail_fast,
        hresult,
        win32_error,
        win32_bool,
        win32_null,
        win32_invalid_handle,
    };

    static import_fallback parse_import_fallback(std::string_view value)
    {
        if (value == "hresult") return import_fallback::hresult;
        if (value == "win32-error") return import_fallback::win32_error;
        if (value == "win32-bool") return import_fallback::win32_bool;
        if (value == "win32-null") return import_fallback::win32_null;
        if (value == "win32-invalid-handle") return import_fallback::win32_invalid_handle;
        throw_invalid("Unknown delay fallback policy: ", value);
    }

    struct delay_policy
    {
        import_fallback fallback{ import_fallback::fail_fast };
        std::set<unsigned> outputs;
    };

    using import_list = std::map<std::string, delay_policy>;

    static import_list read_import_list(std::filesystem::path const& path, bool allow_fallback = false)
    {
        import_list entries;
        std::ifstream input{ path };
        if (!input)
        {
            throw_invalid("Cannot open import list: ", path.string());
        }
        for (std::string line; std::getline(input, line);)
        {
            auto const start = line.find_first_not_of(" \t\r");
            if (start == line.npos || line[start] == '#')
            {
                continue;
            }
            auto const entry = std::string_view{ line }.substr(start, line.find_last_not_of(" \t\r") - start + 1);
            auto const separator = entry.find_first_of(" \t");
            auto const name = entry.substr(0, separator);
            if (name.find('.') == name.npos || !import_namespace(name) ||
                (!allow_fallback && separator != entry.npos))
            {
                throw_invalid("Expected a qualified metadata export in ", path.string(), ": ", entry);
            }
            delay_policy policy;
            if (separator != entry.npos)
            {
                auto tail = entry.substr(separator);
                auto next = [&]
                {
                    tail.remove_prefix(tail.find_first_not_of(" \t"));
                    auto const token = tail.substr(0, tail.find_first_of(" \t"));
                    tail.remove_prefix(token.size());
                    return token;
                };
                policy.fallback = parse_import_fallback(next());
                while (!tail.empty())
                {
                    auto const token = next();
                    unsigned index{};
                    auto const end = token.data() + token.size();
                    auto const parsed = std::from_chars(token.data(), end, index);
                    if (parsed.ec != std::errc{} || parsed.ptr != end || index == 0 ||
                        !policy.outputs.insert(index).second)
                    {
                        throw_invalid("Invalid or duplicate fallback output index for ", name, ": ", token);
                    }
                }
            }
            if (!entries.emplace(name, std::move(policy)).second)
            {
                throw_invalid("Duplicate export in ", path.string(), ": ", name);
            }
        }
        if (!input.eof())
        {
            throw_invalid("Cannot read import list: ", path.string());
        }
        return entries;
    }

    static bool supports_x64(CustomAttribute const& architecture)
    {
        if (!architecture)
        {
            return true;
        }
        auto const value = architecture.Value();
        auto const& element = std::get<ElemSig>(value.FixedArgs().at(0).value);
        auto const& mask = std::get<ElemSig::EnumValue>(element.value);
        constexpr unsigned architecture_x64 = 2;
        return std::visit([architecture_x64](auto flags)
            { return (static_cast<unsigned>(flags) & architecture_x64) != 0; }, mask.value);
    }

    static std::string import_dll(std::string_view name)
    {
        std::string dll{ name };
        std::transform(dll.begin(), dll.end(), dll.begin(),
            [](char c) { return ('A' <= c && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; });
        auto const dot = dll.find('.');
        auto const stem = std::string_view{ dll }.substr(0, dot);
        if (stem.empty() || !std::all_of(stem.begin(), stem.end(), [](char c)
            { return ('a' <= c && c <= 'z') || ('0' <= c && c <= '9') || c == '-' || c == '_'; }) ||
            (dot != dll.npos && dll.substr(dot) != ".dll"))
        {
            throw_invalid("Unsupported import DLL name: ", name);
        }
        if (dot == dll.npos)
        {
            dll += ".dll";
        }
        return dll;
    }

    struct selected_import
    {
        MethodDef method;
        std::string dll;
        std::string_view entry;
    };

    static std::string_view import_primitive(ElementType type)
    {
        switch (type)
        {
        case ElementType::Void: return "void";
        case ElementType::Char: return "wchar_t";
        case ElementType::I1: return "signed char";
        case ElementType::U1: return "unsigned char";
        case ElementType::I2: return "short";
        case ElementType::U2: return "unsigned short";
        case ElementType::I4: return "int";
        case ElementType::U4: return "unsigned int";
        case ElementType::I8:
        case ElementType::I: return "long long";
        case ElementType::U8:
        case ElementType::U: return "unsigned long long";
        case ElementType::R4: return "float";
        case ElementType::R8: return "double";
        default: throw_invalid("Unsupported primitive in x64 import signature");
        }
    }

    struct import_types
    {
        std::set<std::pair<std::string_view, std::string_view>> opaque_types;

        std::string render(TypeSig const& signature, bool read_only = false)
        {
            if (signature.is_array() || signature.is_szarray())
            {
                throw_invalid("Array requires marshalling");
            }
            auto const pointers = signature.ptr_count();
            auto result = call(signature.Type(),
                [&](ElementType element)
                {
                    return std::string{ import_primitive(element) };
                },
                [&](coded_index<TypeDefOrRef> const& index)
                {
                    auto const type = find(index);
                    if (!type || is_nested(type) ||
                        !supports_x64(get_attribute(type, import_metadata_namespace, "SupportedArchitectureAttribute")))
                    {
                        throw_invalid("Import signature uses a missing, nested, or non-x64 type");
                    }
                    if (type.is_enum())
                    {
                        return std::string{ import_primitive(type.get_enum_definition().m_underlying_type) };
                    }
                    if (get_attribute(type, import_metadata_namespace, "NativeTypedefAttribute"))
                    {
                        auto const fields = type.FieldList();
                        if (fields.second - fields.first != 1 || fields.first.Flags().Static())
                        {
                            throw_invalid("Unsupported native typedef: ", type.TypeName());
                        }
                        return render(fields.first.Signature().Type());
                    }
                    auto const ns = type.TypeNamespace();
                    auto const name = type.TypeName();
                    if (!pointers || get_category(type) != category::struct_type ||
                        !import_namespace(ns) || !import_identifier(name))
                    {
                        throw_invalid("Unsupported import type: ", ns, ".", name);
                    }
                    opaque_types.emplace(ns, name);
                    writer w;
                    w.write("::win32::@::%", ns, name);
                    return w.flush_to_string();
                },
                [&](auto const&) -> std::string
                {
                    throw_invalid("Unsupported generic type in x64 import signature");
                });
            result.append(pointers, '*');
            // Const on a metadata string typedef describes its pointee.
            if (read_only && result.find('*') == result.size() - 1)
            {
                result.insert(0, "const ");
            }
            return result;
        }
    };

    struct import_signature
    {
        std::string result{ "void" };
        std::string params;
        std::string args;
        std::string fallback_body;

        import_signature(import_types& types, MethodDef const& method, delay_policy const& policy)
        {
            auto const sig = method.Signature();
            auto const parameters = method.ParamList();
            auto render = [&](auto const& value, unsigned sequence)
            {
                if (value.ByRef() || value.CustomMod().first != value.CustomMod().second)
                {
                    throw_invalid("Import signature requires marshalling");
                }
                auto const row = std::find_if(parameters.first, parameters.second,
                    [&](Param const& p) { return p.Sequence() == sequence; });
                if (row != parameters.second && row.FieldMarshal())
                {
                    throw_invalid("Import signature requires marshalling");
                }
                auto const read_only = row != parameters.second &&
                    get_attribute(row, import_metadata_namespace, "ConstAttribute");
                auto type = types.render(value.Type(), read_only);
                if (policy.outputs.count(sequence))
                {
                    if (row == parameters.second || !row.Flags().Out() || row.Flags().In() ||
                        read_only || type.back() != '*' ||
                        get_attribute(row, import_metadata_namespace, "NativeArrayInfoAttribute") ||
                        get_attribute(row, import_metadata_namespace, "MemorySizeAttribute") ||
                        (type[type.size() - 2] != '*' && (type == "void*" || type == "wchar_t*" ||
                            type == "signed char*" || type == "unsigned char*" || type.front() == ':')))
                    {
                        throw_invalid("Fallback cannot safely clear parameter ", std::to_string(sequence));
                    }
                    auto const arg = "arg" + std::to_string(sequence);
                    fallback_body += "        if (" + arg + ") { *" + arg + " = {}; }\n";
                }
                return type;
            };
            if (sig.CallConvention() != CallingConvention::Default)
            {
                throw_invalid("Expected a static non-variadic import");
            }
            if (sig.ReturnType())
            {
                result = render(sig.ReturnType(), 0);
            }
            unsigned index{};
            for (auto const& param : sig.Params())
            {
                if (index != 0)
                {
                    params += ", ";
                    args += ", ";
                }
                auto const name = "arg" + std::to_string(++index);
                params += render(param, index) + " " + name;
                args += name;
            }

            if (!policy.outputs.empty() && *policy.outputs.rbegin() > index)
            {
                throw_invalid("Fallback output index exceeds parameter count: ", std::to_string(*policy.outputs.rbegin()));
            }
            switch (policy.fallback)
            {
            case import_fallback::fail_fast:
                fallback_body = "        win32_imports::unavailable();\n";
                return;
            case import_fallback::hresult:
                if (result == "int")
                {
                    fallback_body += "        return win32_imports::not_implemented_hresult;\n";
                    return;
                }
                break;
            case import_fallback::win32_error:
                if (result == "unsigned int")
                {
                    fallback_body += "        return win32_imports::call_not_implemented;\n";
                    return;
                }
                break;
            case import_fallback::win32_bool:
                if (result == "int" || result == "unsigned char")
                {
                    fallback_body += "        win32_imports::set_not_implemented_error();\n        return 0;\n";
                    return;
                }
                break;
            case import_fallback::win32_null:
                if (result.back() == '*')
                {
                    fallback_body += "        win32_imports::set_not_implemented_error();\n        return nullptr;\n";
                    return;
                }
                break;
            case import_fallback::win32_invalid_handle:
                if (result == "void*")
                {
                    fallback_body += "        win32_imports::set_not_implemented_error();\n"
                        "        return reinterpret_cast<void*>(~0ull);\n";
                    return;
                }
                break;
            }
            throw_invalid("Fallback policy does not match the ABI return type: ", result);
        }
    };

    static void save_import_file(writer& w, std::filesystem::path const& path)
    {
        std::ofstream file;
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file.open(path);
        file << w.flush_to_string();
        file.close();
    }

    static void generate_imports(cache const& metadata, std::filesystem::path const& exports,
        std::filesystem::path const& delay, std::filesystem::path const& output, bool direct_coff)
    {
        auto const names = read_import_list(exports);
        auto const optional = delay.empty() ? import_list{} : read_import_list(delay, true);
        if (names.empty())
        {
            throw_invalid("Export list is empty");
        }
        for (auto const& [name, fallback] : optional)
        {
            if (!names.count(name))
            {
                throw_invalid("Delay-load export is not selected: ", name);
            }
        }

        std::map<std::string, selected_import> selected;
        std::set<std::string_view> bootstrap;
        for (auto const& row : metadata.databases().front().ImplMap)
        {
            auto const member = row.MemberForwarded();
            if (!member || member.type() != MemberForwarded::MethodDef)
            {
                continue;
            }
            auto const method = member.get_row<MethodDef>();
            auto const owner = method.Parent();
            if (owner.TypeName() != "Apis" || method.Flags().Access() != MemberAccess::Public ||
                !method.Flags().Static() || !method.Flags().PInvokeImpl())
            {
                continue;
            }
            auto const method_name = method.Name();
            auto const name = std::string{ owner.TypeNamespace() } + '.' + std::string{ method_name };
            auto const entry = row.ImportName();
            auto const is_loader = !optional.empty() &&
                std::find(std::begin(loader_exports), std::end(loader_exports), entry) != std::end(loader_exports);
            if (!names.count(name) && !is_loader)
            {
                continue;
            }
            if (!supports_x64(get_attribute(method, import_metadata_namespace, "SupportedArchitectureAttribute")) ||
                !supports_x64(get_attribute(owner, import_metadata_namespace, "SupportedArchitectureAttribute")))
            {
                continue;
            }
            auto const dll = import_dll(row.ImportScope().Name());
            if (is_loader && dll == "kernel32.dll")
            {
                bootstrap.insert(entry);
                if (optional.count(name))
                {
                    throw_invalid("Delay-load runtime requires this eager export: ", name);
                }
            }
            if (!names.count(name))
            {
                continue;
            }
            auto const flags = row.MappingFlags();
            auto const convention = flags & 0x0700;
            if (!(flags & 1) || (convention != 0x0100 && convention != 0x0200 && convention != 0x0300) ||
                !import_identifier(entry))
            {
                throw_invalid("Expected an exact-spelling named x64 import: ", name);
            }
            if (!selected.emplace(name, selected_import{ method, dll, entry }).second)
            {
                throw_invalid("Ambiguous x64 import: ", name);
            }
        }

        import_types types;
        writer header, stubs;
        std::map<std::string, std::set<std::string_view>> dlls;
        std::set<std::pair<std::string_view, std::string>> public_names;
        std::set<std::string_view> eager_symbols;
        for (auto entry : bootstrap)
        {
            dlls["kernel32.dll"].insert(entry);
        }
        if (!optional.empty() && bootstrap.size() != std::size(loader_exports))
        {
            throw_invalid("Metadata unit does not contain all kernel32 delay-load runtime imports");
        }
        delay_policy const no_fallback;
        for (auto const& [name, unused] : names)
        {
            auto const found = selected.find(name);
            if (found == selected.end())
            {
                throw_invalid("No public named P/Invoke for x64: ", name);
            }
            auto const& [method, dll, entry] = found->second;
            auto const ns = method.Parent().TypeNamespace();
            auto const method_name = method.Name();
            auto const option = optional.find(name);
            auto const lazy = option != optional.end();
            if (!public_names.emplace(ns, method_name).second ||
                (lazy && !public_names.emplace(ns, "Is" + std::string{ method_name } + "Present").second))
            {
                throw_invalid("Projected name collision: ", name);
            }
            import_signature const sig = [&]
            {
                try
                {
                    return import_signature{ types, method, lazy ? option->second : no_fallback };
                }
                catch (std::invalid_argument const& e)
                {
                    throw_invalid(name, ": ", e.what());
                }
            }();
            if (lazy)
            {
                stubs.write(R"(namespace win32::@
{
    namespace
    {
        void* volatile %_address{};
        auto resolve_%() noexcept
        {
            return win32_imports::resolve(%_address, L"%", "%");
        }
    }

    bool Is%Present() noexcept { return resolve_%() != nullptr; }

    % %(%) noexcept
    {
        if (auto address = resolve_%())
        {
            return reinterpret_cast<decltype(&%)>(address)(%);
        }
%    }
}

)", ns, method_name, method_name, method_name, dll, entry, method_name, method_name,
                    sig.result, method_name, sig.params, method_name, method_name, sig.args, sig.fallback_body);
                header.write("namespace win32::@\n{\n    bool Is%Present() noexcept;\n    % %(%) noexcept;\n}\n\n",
                    ns, method_name, sig.result, method_name, sig.params);
            }
            else
            {
                if (!eager_symbols.insert(entry).second ||
                    (bootstrap.count(entry) && dll != "kernel32.dll"))
                {
                    throw_invalid("Duplicate eager COFF symbol: ", entry);
                }
                dlls[dll].insert(entry);
                header.write(R"(namespace win32::_imports
{
    extern "C" __declspec(dllimport) % __stdcall %(%) noexcept;
}

namespace win32::@
{
    inline % %(%) noexcept { return ::win32::_imports::%(%); }
}

)", sig.result, entry, sig.params, ns, sig.result, method_name, sig.params, entry, sig.args);
            }
        }
        for (auto const& [name, fallback] : optional)
        {
            auto const& item = selected.at(name);
            if (auto const dll = dlls.find(item.dll); dll != dlls.end() && dll->second.count(item.entry))
            {
                throw_invalid("Cannot import the same export eagerly and lazily: ", name);
            }
        }
        if (std::filesystem::exists(output) && !std::filesystem::is_empty(output))
        {
            throw_invalid("Import output directory must be empty: ", output.string());
        }
        std::filesystem::create_directories(output / "win32");
        for (auto const& [dll, entries] : dlls)
        {
            if (direct_coff)
            {
                coff::write_library(output / (dll + ".lib"), dll, entries);
                continue;
            }
            writer def;
            def.write("LIBRARY %\nEXPORTS\n", dll);
            for (auto entry : entries)
            {
                def.write("    %\n", entry);
            }
            save_import_file(def, output / (dll + ".def"));
        }

        writer projection;
        projection.write(R"(#pragma once

#if !defined(_M_X64) || defined(_M_ARM64EC) || defined(_M_HYBRID)
#error The cppwin32 import projection requires Windows x64.
#endif

static_assert(sizeof(void*) == 8 && sizeof(wchar_t) == 2);

)");
        for (auto const& [ns, name] : types.opaque_types)
        {
            projection.write("namespace win32::@ { struct %; }\n", ns, name);
        }
        projection.write("\n");
        projection.write(header.flush_to_string());
        save_import_file(projection, output / "win32" / "imports.h");
        if (!optional.empty())
        {
            writer source;
            source.write("#include \"win32/imports.h\"\n#include \"delay_load.h\"\n\n");
            source.write(stubs.flush_to_string());
            save_import_file(source, output / "delay_stubs.cpp");
        }
    }
}
