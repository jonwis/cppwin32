#pragma once

#include "import_type_closure.h"

namespace cppwin32
{
    static std::string_view cpp_import_primitive(ElementType type)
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

    using cpp_import_names = std::set<std::pair<std::string_view, std::string>>;

    struct cpp_import_types
    {
        cpp_import_names& names;
        std::set<std::string_view> namespaces;
        import_structures structures;
        std::map<std::string, import_enum_type, std::less<>> enums;

        void claim_namespace(std::string_view ns, std::string_view owner)
        {
            std::string_view parent;
            size_t start{};
            for (;;)
            {
                auto const dot = ns.find('.', start);
                auto const segment = ns.substr(start, dot == ns.npos ? ns.npos : dot - start);
                auto const prefix = ns.substr(0, dot);
                if (!usable_cpp_import_name(segment) || (parent.empty() && segment == "_imports"))
                {
                    throw_invalid("Reserved or invalid C++ import namespace: ", ns, " in ", owner);
                }
                if (namespaces.insert(prefix).second && !names.emplace(parent, segment).second)
                {
                    throw_invalid("Projected name collision: ", prefix, " in ", owner);
                }
                if (dot == ns.npos)
                {
                    break;
                }
                parent = prefix;
                start = dot + 1;
            }
        }

        void claim_type(TypeDef type, std::string_view owner)
        {
            auto const ns = type.TypeNamespace();
            auto const name = type.TypeName();
            claim_namespace(ns, owner);
            if (!usable_cpp_import_name(name))
            {
                throw_invalid("Reserved or invalid C++ import type: ", name, " in ", owner);
            }
            if (!names.emplace(ns, name).second)
            {
                throw_invalid("Projected name collision: ", std::string{ ns } + '.' + std::string{ name }, " in ", owner);
            }
        }

        static std::string qualified_name(TypeDef type)
        {
            writer w;
            w.write("::win32::@::%", type.TypeNamespace(), type.TypeName());
            return w.flush_to_string();
        }

        std::string base_name(import_type const& type, std::string_view owner, TypeDef context,
            CustomAttribute association)
        {
            if (type.opaque)
            {
                auto name = qualified_name(type.opaque);
                if (structures.add(name, type.opaque, owner, "C++"))
                {
                    claim_type(type.opaque, owner);
                }
                return name;
            }
            auto const enumeration = find_import_enum(type, context, association, owner, "C++");
            if (enumeration.type)
            {
                auto name = qualified_name(enumeration.type);
                auto const [entry, inserted] = enums.try_emplace(name, enumeration);
                if (inserted)
                {
                    claim_type(enumeration.type, owner);
                }
                else if (entry->second.type != enumeration.type)
                {
                    throw_invalid("C++ enum type collision: ", name, " in ", owner);
                }
                // Preserve the ABI's signedness and pointer type for associations on primitive signatures.
                if (enumeration.element == type.element && (type.enumeration || type.pointers == 0))
                {
                    return name;
                }
            }
            return std::string{ cpp_import_primitive(type.element) };
        }

        static void write_enum(writer& projection, import_enum_type const& enumeration)
        {
            auto const type = enumeration.type;
            auto const name = type.TypeName();
            auto const primitive = cpp_import_primitive(enumeration.element);
            projection.write("namespace win32::@\n{\n    enum class % : %\n    {\n", type.TypeNamespace(), name, primitive);
            std::set<std::string_view> members;
            visit_import_enum_members(type, enumeration.element, name, "C++", [&](auto member, auto const& literal)
            {
                if (!usable_cpp_import_name(member) || name == member || !members.insert(member).second)
                {
                    throw_invalid("Reserved, invalid, or duplicate C++ import enum member: ", name, "::", member);
                }
                projection.write("        % = %,\n", member, literal);
            });
            projection.write("    };\n");
            if (get_attribute(type, "System", "FlagsAttribute"))
            {
                for (auto op : { "|", "&", "^" })
                {
                    projection.write("    constexpr % operator%(% left, % right) noexcept\n"
                        "    {\n        return static_cast<%>(static_cast<%>(left) % static_cast<%>(right));\n    }\n"
                        "    constexpr %& operator%=(%& left, % right) noexcept { return left = left % right; }\n",
                        name, op, name, name, name, primitive, op, primitive, name, op, name, name, op);
                }
                projection.write("    constexpr % operator~(% value) noexcept\n"
                    "    {\n        return static_cast<%>(~static_cast<%>(value));\n    }\n",
                    name, name, name, primitive);
            }
            projection.write("}\n\n");
        }

        void write(writer& projection)
        {
            structures.collect("C++", usable_cpp_import_name, [&](auto const& type, auto owner, auto context, auto association)
            {
                return base_name(type, owner, context, association);
            });
            for (auto const& [name, structure] : structures.items)
            {
                projection.write("namespace win32::@ { struct %; }\n",
                    structure.type.TypeNamespace(), structure.type.TypeName());
            }
            projection.write("\n");
            for (auto const& [name, enumeration] : enums)
            {
                write_enum(projection, enumeration);
            }
            structures.write("C++", [&](auto const&, import_structure const& item)
            {
                auto const name = item.type.TypeName();
                projection.write("#pragma pack(push, %)\nnamespace win32::@\n{\n    struct %\n    {\n",
                    static_cast<uint32_t>(item.pack), item.type.TypeNamespace(), name);
                for (auto const& field : item.members)
                {
                    if (field.name == name)
                    {
                        throw_invalid("C++ structure field collides with its type: ", name, ".", field.name);
                    }
                    projection.write("        %% %", field.base, std::string(field.pointers, '*'), field.name);
                    if (field.count)
                    {
                        projection.write("[%]", field.count);
                    }
                    projection.write(";\n");
                }
                projection.write("    };\n}\n#pragma pack(pop)\n\n");
            });
        }
    };

    static void write_cpp_imports(import_selection const& selection, std::filesystem::path const& output,
        bool direct_coff, bool type_closure)
    {
        constexpr std::string_view arg_prefix = "arg";
        cpp_import_names public_names;
        cpp_import_types types{ public_names, {}, {}, {} };
        std::set<std::pair<std::string_view, std::string_view>> opaque_types;
        auto render_type = [&](import_parameter const& param)
        {
            auto const& type = param.type;
            if (!type.opaque)
            {
                return std::string{ cpp_import_primitive(type.element) };
            }
            auto const ns = type.opaque.TypeNamespace();
            auto const name = type.opaque.TypeName();
            opaque_types.emplace(ns, name);
            writer w;
            w.write("::win32::@::%", ns, name);
            return w.flush_to_string();
        };

        writer header, stubs;
        for (auto const& [qualified, item] : selection.declarations)
        {
            auto const& [method, dll, entry] = item.target;
            auto const ns = method.Parent().TypeNamespace();
            auto const name = method.Name();
            if (type_closure)
            {
                types.claim_namespace(ns, qualified);
                if (!usable_cpp_import_name(name) || (!item.delay && !usable_cpp_import_name(entry)))
                {
                    throw_invalid("Reserved or invalid C++ import function: ", qualified);
                }
            }
            if (!public_names.emplace(ns, name).second ||
                (item.delay && !public_names.emplace(ns, "Is" + std::string{ name } + "Present").second))
            {
                throw_invalid("Projected name collision: ", qualified);
            }
            auto const sig = render_import_signature(item.signature, [&](import_parameter const& param)
            {
                if (!type_closure)
                {
                    return render_type(param);
                }
                auto const association = param.metadata ?
                    get_attribute(param.metadata, import_metadata_namespace, "AssociatedEnumAttribute") : CustomAttribute{};
                return types.base_name(param.type, qualified, method.Parent(), association);
            },
                [&](size_t i) { return std::string{ arg_prefix } + std::to_string(i + 1); }, "");
            if (item.delay)
            {
                header.write("namespace win32::@\n{\n    bool Is%Present() noexcept;\n    % %(%) noexcept;\n}\n\n",
                    ns, name, sig.result, name, sig.params);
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
)", ns, name, name, name, dll, entry, name, name, sig.result, name, sig.params, name, name, sig.args);
                auto const enum_result = type_closure && types.enums.count(sig.result) ? std::string_view{ sig.result } :
                    std::string_view{};
                write_import_fallback(stubs, *item.delay, arg_prefix, "~0ull", enum_result);
                stubs.write("    }\n}\n\n");
            }
            else
            {
                header.write(R"(namespace win32::_imports
{
    extern "C" __declspec(dllimport) % __stdcall %(%) noexcept;
}

namespace win32::@
{
    inline % %(%) noexcept { return ::win32::_imports::%(%); }
}

)", sig.result, entry, sig.params, ns, sig.result, name, sig.params, entry, sig.args);
            }
        }

        writer projection;
        projection.write(import_header);
        projection.write("static_assert(sizeof(void*) == 8 && sizeof(wchar_t) == 2);\n\n");
        if (type_closure)
        {
            types.write(projection);
        }
        else
        {
            for (auto const& [ns, name] : opaque_types)
            {
                projection.write("namespace win32::@ { struct %; }\n", ns, name);
            }
            projection.write("\n");
        }
        projection.write(header.flush_to_string());
        save_import_projection(selection, projection, stubs, output, direct_coff);
    }
}
