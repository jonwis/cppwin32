#pragma once

#include <charconv>
#include <optional>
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
            auto const prefix = !allow_fallback && name.back() == '*';
            auto const qualified = name.substr(0, name.size() - prefix);
            if (qualified.find('.') == qualified.npos || !import_namespace(qualified) ||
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
            if (!entries.emplace(name, std::move(policy)).second && !prefix)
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

    struct import_type
    {
        ElementType element{};
        TypeDef opaque;
        size_t pointers{};
        bool narrow_character{};
        TypeDef enumeration{};

        bool clearable() const
        {
            return pointers > 1 || (pointers == 1 && !opaque && element != ElementType::Void &&
                element != ElementType::Char && element != ElementType::I1 && element != ElementType::U1);
        }

        bool is_scalar(ElementType type) const
        {
            return !opaque && pointers == 0 && element == type;
        }
    };

    static import_type resolve_import_type(TypeSig const& signature, std::vector<TypeDef>& typedefs,
        bool structure_field = false)
    {
        if ((!structure_field && signature.is_array()) || signature.is_szarray())
        {
            throw_invalid("Array requires marshalling");
        }
        auto const pointers = signature.ptr_count();
        auto result = call(signature.Type(),
            [&](ElementType element)
            {
                return import_type{ element, {}, 0 };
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
                    return import_type{ type.get_enum_definition().m_underlying_type, {}, 0, false, type };
                }
                if (get_attribute(type, import_metadata_namespace, "NativeTypedefAttribute"))
                {
                    auto const fields = type.FieldList();
                    if (fields.second - fields.first != 1 || fields.first.Flags().Static())
                    {
                        throw_invalid("Unsupported native typedef: ", type.TypeName());
                    }
                    if (std::find(typedefs.begin(), typedefs.end(), type) != typedefs.end())
                    {
                        throw_invalid("Cyclic native typedef: ", type.TypeName());
                    }
                    typedefs.push_back(type);
                    auto const field = fields.first.Signature();
                    if (structure_field && (fields.first.FieldMarshal() || field.CustomMod().first != field.CustomMod().second ||
                        field.Type().is_array() || field.Type().has_custom_modifiers()))
                    {
                        throw_invalid("Unsupported native typedef field: ", type.TypeName());
                    }
                    auto native = resolve_import_type(field.Type(), typedefs, structure_field);
                    if (type.TypeNamespace() == "Windows.Win32.Foundation" && !native.opaque &&
                        (native.element == ElementType::I1 || native.element == ElementType::U1))
                    {
                        // WinMD uses PSTR with a const annotation for PCSTR, and CHAR for ANSI array elements.
                        auto const name = type.TypeName();
                        native.narrow_character |= (name == "CHAR" && native.pointers == 0) ||
                            (name == "PSTR" && native.pointers == 1);
                    }
                    return native;
                }
                auto const ns = type.TypeNamespace();
                auto const name = type.TypeName();
                if ((!pointers && !structure_field) || get_category(type) != category::struct_type ||
                    !import_namespace(ns) || !import_identifier(name))
                {
                    throw_invalid("Unsupported import type: ", ns, ".", name);
                }
                return import_type{ {}, type, 0 };
            },
            [&](auto const&) -> import_type
            {
                throw_invalid("Unsupported generic type in x64 import signature");
            });
        if (!result.opaque)
        {
            switch (result.element)
            {
            case ElementType::Void: case ElementType::Char:
            case ElementType::I1: case ElementType::U1: case ElementType::I2: case ElementType::U2:
            case ElementType::I4: case ElementType::U4: case ElementType::I8: case ElementType::U8:
            case ElementType::I: case ElementType::U: case ElementType::R4: case ElementType::R8:
                break;
            default:
                throw_invalid("Unsupported primitive in x64 import signature");
            }
        }
        result.pointers += pointers;
        return result;
    }

    struct import_parameter
    {
        import_type type;
        bool read_only{};
        std::string_view name;
        Param metadata{};
    };

    struct import_signature
    {
        import_parameter result{ { ElementType::Void, {}, 0 }, false, {} };
        std::vector<import_parameter> params;

        import_signature(MethodDef const& method, delay_policy const& policy)
        {
            auto const sig = method.Signature();
            auto const parameters = method.ParamList();
            auto resolve = [&](auto const& value, unsigned sequence)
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
                std::vector<TypeDef> typedefs;
                auto const type = resolve_import_type(value.Type(), typedefs);
                if (policy.outputs.count(sequence))
                {
                    if (row == parameters.second || !row.Flags().Out() || row.Flags().In() ||
                        read_only || !type.clearable() ||
                        get_attribute(row, import_metadata_namespace, "NativeArrayInfoAttribute") ||
                        get_attribute(row, import_metadata_namespace, "MemorySizeAttribute"))
                    {
                        throw_invalid("Fallback cannot safely clear parameter ", std::to_string(sequence));
                    }
                }
                return import_parameter{ type, read_only, row != parameters.second ? row.Name() : std::string_view{},
                    row != parameters.second ? row : Param{} };
            };
            if (sig.CallConvention() != CallingConvention::Default)
            {
                throw_invalid("Expected a static non-variadic import");
            }
            if (sig.ReturnType())
            {
                result = resolve(sig.ReturnType(), 0);
            }
            unsigned index{};
            for (auto const& param : sig.Params())
            {
                params.push_back(resolve(param, ++index));
            }

            if (!policy.outputs.empty() && *policy.outputs.rbegin() > index)
            {
                throw_invalid("Fallback output index exceeds parameter count: ", std::to_string(*policy.outputs.rbegin()));
            }
            auto const& type = result.type;
            switch (policy.fallback)
            {
            case import_fallback::fail_fast:
                return;
            case import_fallback::hresult:
                if (type.is_scalar(ElementType::I4)) return;
                break;
            case import_fallback::win32_error:
                if (type.is_scalar(ElementType::U4)) return;
                break;
            case import_fallback::win32_bool:
                if (type.is_scalar(ElementType::I4) || type.is_scalar(ElementType::U1)) return;
                break;
            case import_fallback::win32_null:
                if (type.pointers) return;
                break;
            case import_fallback::win32_invalid_handle:
                if (!type.opaque && type.element == ElementType::Void && type.pointers == 1) return;
                break;
            }
            throw_invalid("Fallback policy does not match the ABI return type");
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

    struct import_declaration
    {
        selected_import target;
        import_signature signature;
        std::optional<delay_policy> delay;
    };

    struct import_selection
    {
        std::set<std::string_view> bootstrap;
        std::map<std::string, std::set<std::string_view>> dlls;
        std::map<std::string, import_declaration> declarations;
    };

    static import_selection select_imports(cache const& metadata, std::filesystem::path const& exports,
        std::filesystem::path const& delay)
    {
        auto const names = read_import_list(exports);
        auto const optional = delay.empty() ? import_list{} : read_import_list(delay, true);
        if (names.empty())
        {
            throw_invalid("Export list is empty");
        }
        std::vector<std::string_view> prefixes;
        std::set<std::string_view> unmatched;
        for (auto const& [name, unused] : names)
        {
            unmatched.insert(name);
            if (name.back() == '*')
            {
                prefixes.push_back(name);
            }
        }

        std::map<std::string, selected_import> selected;
        import_selection selection;
        auto& [bootstrap, dlls, declarations] = selection;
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
            auto const exact = names.count(name) != 0;
            auto const matches = [&](std::string_view selector)
            {
                auto const prefix = selector.substr(0, selector.size() - 1);
                auto const dot = prefix.rfind('.');
                return owner.TypeNamespace() == prefix.substr(0, dot) &&
                    method_name.substr(0, prefix.size() - dot - 1) == prefix.substr(dot + 1);
            };
            auto const matched = exact || std::any_of(prefixes.begin(), prefixes.end(), matches);
            if (!matched && !is_loader)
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
            if (!matched)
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
            unmatched.erase(name);
            for (auto prefix : prefixes)
            {
                if (matches(prefix))
                {
                    unmatched.erase(prefix);
                }
            }
        }
        if (!unmatched.empty())
        {
            throw_invalid("No public named P/Invoke for x64: ", *unmatched.begin());
        }
        for (auto const& [name, fallback] : optional)
        {
            if (!selected.count(name))
            {
                throw_invalid("Delay-load export is not selected: ", name);
            }
        }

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
        for (auto const& [name, target] : selected)
        {
            auto const& [method, dll, entry] = target;
            auto const option = optional.find(name);
            auto const lazy = option != optional.end();
            auto sig = [&]
            {
                try
                {
                    return import_signature{ method, lazy ? option->second : no_fallback };
                }
                catch (std::invalid_argument const& e)
                {
                    throw_invalid(name, ": ", e.what());
                }
            }();
            if (!lazy)
            {
                if (!eager_symbols.insert(entry).second ||
                    (bootstrap.count(entry) && dll != "kernel32.dll"))
                {
                    throw_invalid("Duplicate eager COFF symbol: ", entry);
                }
                dlls[dll].insert(entry);
            }
            declarations.emplace(name, import_declaration{ target, std::move(sig),
                lazy ? std::optional{ option->second } : std::nullopt });
        }
        for (auto const& [name, fallback] : optional)
        {
            auto const& item = selected.at(name);
            if (auto const dll = dlls.find(item.dll); dll != dlls.end() && dll->second.count(item.entry))
            {
                throw_invalid("Cannot import the same export eagerly and lazily: ", name);
            }
        }
        return selection;
    }

    static void save_import_projection(import_selection const& selection, writer& projection, writer& stubs,
        std::filesystem::path const& output, bool direct_coff)
    {
        if (std::filesystem::exists(output) && !std::filesystem::is_empty(output))
        {
            throw_invalid("Import output directory must be empty: ", output.string());
        }
        std::filesystem::create_directories(output / "win32");
        for (auto const& [dll, entries] : selection.dlls)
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

        save_import_file(projection, output / "win32" / "imports.h");
        if (!selection.bootstrap.empty())
        {
            writer source;
            source.write("#include \"win32/imports.h\"\n#include \"delay_load.h\"\n\n");
            source.write(stubs.flush_to_string());
            save_import_file(source, output / "delay_stubs.cpp");
        }
    }

    inline constexpr std::string_view import_header = R"(#pragma once

#if !defined(_M_X64) || defined(_M_ARM64EC) || defined(_M_HYBRID)
#error The cppwin32 import projection requires Windows x64.
#endif

)";

    struct import_signature_text
    {
        std::string result;
        std::string params;
        std::string args;
    };

    template <typename RenderType, typename ArgName>
    static import_signature_text render_import_signature(import_signature const& sig, RenderType render_type,
        ArgName arg_name, std::string_view empty_params)
    {
        auto render_param = [&](import_parameter const& param)
        {
            std::string result = render_type(param);
            result.append(param.type.pointers, '*');
            // Const on a metadata string typedef describes its pointee.
            if (param.read_only && param.type.pointers == 1)
            {
                result.insert(0, "const ");
            }
            return result;
        };
        import_signature_text text{ render_param(sig.result), {}, {} };
        for (size_t i = 0; i != sig.params.size(); ++i)
        {
            if (i)
            {
                text.params += ", ";
                text.args += ", ";
            }
            auto const arg = arg_name(i);
            text.params += render_param(sig.params[i]) + ' ' + arg;
            text.args += arg;
        }
        if (sig.params.empty())
        {
            text.params = empty_params;
        }
        return text;
    }

    static void write_import_fallback(writer& stubs, delay_policy const& policy,
        std::string_view arg_prefix, std::string_view invalid_handle_bits, std::string_view enum_result = {})
    {
        if (policy.fallback == import_fallback::fail_fast)
        {
            stubs.write("        win32_imports::unavailable();\n");
            return;
        }
        for (auto index : policy.outputs)
        {
            auto const arg = std::string{ arg_prefix } + std::to_string(index);
            stubs.write("        if (%) { *% = {}; }\n", arg, arg);
        }
        auto const write_scalar_return = [&](std::string_view value)
        {
            if (enum_result.empty())
            {
                stubs.write("        return %;\n", value);
            }
            else
            {
                stubs.write("        return static_cast<%>(%);\n", enum_result, value);
            }
        };
        switch (policy.fallback)
        {
        case import_fallback::hresult:
            write_scalar_return("win32_imports::not_implemented_hresult");
            return;
        case import_fallback::win32_error:
            write_scalar_return("win32_imports::call_not_implemented");
            return;
        default:
            stubs.write("        win32_imports::set_not_implemented_error();\n");
            break;
        }
        switch (policy.fallback)
        {
        case import_fallback::win32_bool:
            write_scalar_return("0");
            return;
        case import_fallback::win32_null:
            stubs.write("        return nullptr;\n");
            return;
        case import_fallback::win32_invalid_handle:
            stubs.write("        return reinterpret_cast<void*>(%);\n", invalid_handle_bits);
            return;
        default:
            throw_invalid("Unsupported import fallback policy");
        }
    }
}
