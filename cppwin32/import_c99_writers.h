#pragma once

#include "import_type_closure.h"

namespace cppwin32
{
    static std::string_view c99_import_primitive(ElementType type)
    {
        switch (type)
        {
        case ElementType::Void: return "void";
        case ElementType::Char: return "wchar_t";
        case ElementType::U2: return "uint16_t";
        case ElementType::I1: return "int8_t";
        case ElementType::U1: return "uint8_t";
        case ElementType::I2: return "int16_t";
        case ElementType::I4: return "int32_t";
        case ElementType::U4: return "uint32_t";
        case ElementType::I8: return "int64_t";
        case ElementType::U8: return "uint64_t";
        case ElementType::I: return "intptr_t";
        case ElementType::U: return "uintptr_t";
        case ElementType::R4: return "float";
        case ElementType::R8: return "double";
        default: throw_invalid("Unsupported primitive in x64 import signature");
        }
    }

    static bool usable_c99_name(std::string_view name)
    {
        static std::set<std::string_view> const reserved{ "ptrdiff_t", "restrict", "size_t", "win32_imports" };
        auto const fixed_width = name.substr(0, 3) == "int" || name.substr(0, 4) == "uint";
        auto const limits = name.substr(0, 3) == "INT" || name.substr(0, 4) == "UINT";
        auto const suffix = [&](std::string_view value)
        {
            return name.size() >= value.size() && name.substr(name.size() - value.size()) == value;
        };
        return !(!usable_cpp_import_name(name) || name.front() == '_' ||
            name.substr(0, 9) == "cppwin32_" || name.substr(0, 9) == "CPPWIN32_" || reserved.count(name) ||
            (fixed_width && suffix("_t")) || (limits && (suffix("_MIN") || suffix("_MAX") || suffix("_C"))) ||
            name == "PTRDIFF_MIN" || name == "PTRDIFF_MAX" || name == "SIG_ATOMIC_MIN" || name == "SIG_ATOMIC_MAX" ||
            name == "SIZE_MAX" || name == "WCHAR_MIN" || name == "WCHAR_MAX" || name == "WINT_MIN" || name == "WINT_MAX");
    }

    static void claim_c99_name(std::set<std::string>& names, std::string_view name, std::string_view owner)
    {
        if (!usable_c99_name(name))
        {
            throw_invalid("Reserved or invalid C99 identifier: ", name, " in ", owner);
        }
        if (!names.emplace(name).second)
        {
            throw_invalid("C99 name collision: ", name, " in ", owner);
        }
    }

    static std::string c99_type_name(TypeDef type, std::string_view owner)
    {
        auto const original = type.TypeName();
        auto const start = original.find_first_not_of('_');
        if (start == original.npos)
        {
            throw_invalid("Unsupported C99 type name: ", original, " in ", owner);
        }
        return std::string{ original.substr(start) };
    }

    struct c99_import_types
    {
        struct enum_constant
        {
            std::string_view alias;
            std::string literal;
        };

        std::set<std::string>& names;
        bool type_closure;
        import_structures structures;
        std::map<std::string, TypeDef, std::less<>> enums;
        std::map<std::string_view, enum_constant> constants;
        bool uses_wchar{};

        std::string const& add_enum(TypeDef type, ElementType underlying, std::string_view owner)
        {
            auto const alias = c99_type_name(type, owner);
            auto const [entry, inserted] = enums.try_emplace(alias, type);
            if (!inserted)
            {
                if (entry->second != type)
                {
                    throw_invalid("C99 enum type collision: ", alias, " in ", owner);
                }
                return entry->first;
            }
            claim_c99_name(names, alias, owner);
            visit_import_enum_members(type, underlying, alias, "C99", [&](auto name, auto literal)
            {
                claim_c99_name(names, name, alias);
                constants.emplace(name, enum_constant{ entry->first, std::move(literal) });
            });
            return entry->first;
        }

        std::string base_name(import_type const& type, std::string_view owner, TypeDef context,
            CustomAttribute association = {})
        {
            if (!type.opaque)
            {
                if (type_closure)
                {
                    if (auto const [enumeration, underlying] = find_import_enum(type, context, association, owner, "C99"); enumeration)
                    {
                        auto const& alias = add_enum(enumeration, underlying, owner);
                        if (underlying == type.element)
                        {
                            return alias;
                        }
                    }
                }
                uses_wchar |= type.element == ElementType::Char;
                return std::string{ type.narrow_character ? "char" : c99_import_primitive(type.element) };
            }
            auto const alias = c99_type_name(type.opaque, owner);
            if (structures.add(alias, type.opaque, owner, "C99"))
            {
                claim_c99_name(names, alias, owner);
            }
            return alias;
        }

        void write_definition(writer& projection, std::string_view name, import_structure const& item)
        {
            projection.write("#pragma pack(push, %)\nstruct %\n{\n", static_cast<uint32_t>(item.pack), name);
            for (auto const& field : item.members)
            {
                if (structures.items.count(field.name) || enums.count(field.name) || constants.count(field.name))
                {
                    throw_invalid("C99 structure field collides with a type or constant: ", name, ".", field.name);
                }
                projection.write("    %% %", field.base, std::string(field.pointers, '*'), field.name);
                if (field.count)
                {
                    projection.write("[%]", field.count);
                }
                projection.write(";\n");
            }
            projection.write("};\n#pragma pack(pop)\n\n");
        }

        void collect_definitions()
        {
            structures.collect("C99", usable_c99_name, [&](auto const& type, auto owner, auto context, auto association)
            {
                return base_name(type, owner, context, association);
            });
        }

        void write(writer& projection)
        {
            for (auto const& [name, type] : enums)
            {
                projection.write("typedef % %;\n", c99_import_primitive(type.get_enum_definition().m_underlying_type), name);
            }
            for (auto const& [name, type] : structures.items)
            {
                projection.write("typedef struct % %;\n", name, name);
            }
            projection.write("\n");
            if (type_closure)
            {
                structures.write("C99", [&](auto const& name, auto const& item)
                {
                    write_definition(projection, name, item);
                });
            }
        }

        void write_constants(writer& projection) const
        {
            for (auto const& [name, constant] : constants)
            {
                projection.write("#define % ((%) %)\n", name, constant.alias, constant.literal);
            }
        }
    };

    static void write_c99_imports(import_selection const& selection, std::filesystem::path const& output,
        bool direct_coff, bool type_closure)
    {
        constexpr std::string_view arg_prefix = "cppwin32_arg";
        std::set<std::string> names{ selection.bootstrap.begin(), selection.bootstrap.end() };
        c99_import_types types{ names, type_closure, {}, {}, {}, false };
        writer header, stubs;
        for (auto const& [qualified, item] : selection.declarations)
        {
            auto const& [method, dll, entry] = item.target;
            auto const name = method.Name();
            if (!item.delay && (dll != "kernel32.dll" || !selection.bootstrap.count(entry)))
            {
                claim_c99_name(names, entry, qualified);
            }
            if (item.delay || name != entry)
            {
                claim_c99_name(names, name, qualified);
            }
            if (item.delay)
            {
                claim_c99_name(names, "Is" + std::string{ name } + "Present", qualified);
            }
            std::set<std::string> signature_types;
            auto const render_type = [&](import_parameter const& param)
            {
                auto const association = type_closure && param.metadata ?
                    get_attribute(param.metadata, import_metadata_namespace, "AssociatedEnumAttribute") : CustomAttribute{};
                auto base = types.base_name(param.type, qualified, method.Parent(), association);
                if (param.type.opaque || types.enums.count(base))
                {
                    signature_types.insert(base);
                }
                return base;
            };
            auto const internal_name = [&](size_t i) { return std::string{ arg_prefix } + std::to_string(i + 1); };
            auto const stub_sig = render_import_signature(item.signature, render_type, internal_name, "void");
            std::set<std::string_view> used_params;
            auto const sig = render_import_signature(item.signature, render_type, [&](size_t i)
            {
                auto const candidate = item.signature.params[i].name;
                if (usable_c99_name(candidate) && !signature_types.count(std::string{ candidate }) &&
                    (item.delay || name == entry || entry != candidate) && used_params.insert(candidate).second)
                {
                    return std::string{ candidate };
                }
                return internal_name(i);
            }, "void");
            if (item.delay)
            {
                header.write("bool __stdcall Is%Present(void);\n% __stdcall %(%);\n\n",
                    name, sig.result, name, sig.params);
                stubs.write(R"(namespace
{
    void* cppwin32_resolve_%() noexcept
    {
        static void* volatile address{};
        return win32_imports::resolve(address, L"%", "%");
    }
}

extern "C" bool __stdcall Is%Present(void) { return cppwin32_resolve_%() != nullptr; }

extern "C" % __stdcall %(%)
{
    if (auto cppwin32_address = cppwin32_resolve_%())
    {
        return reinterpret_cast<decltype(&%)>(cppwin32_address)(%);
    }
)", name, dll, entry, name, name, stub_sig.result, name, stub_sig.params, name, name, stub_sig.args);
                write_import_fallback(stubs, *item.delay, arg_prefix, "UINTPTR_MAX");
                stubs.write("}\n\n");
            }
            else
            {
                header.write("CPPWIN32_C99_API % __stdcall %(%);\n", sig.result, entry, sig.params);
                if (name != entry)
                {
                    header.write("static inline % %(%) { %%(%); }\n", sig.result, name, sig.params,
                        item.signature.result.type.is_scalar(ElementType::Void) ? "" : "return ", entry, sig.args);
                }
                header.write("\n");
            }
        }

        if (type_closure)
        {
            types.collect_definitions();
        }
        writer projection;
        projection.write(import_header);
        projection.write("#include <stdint.h>\n");
        if (types.uses_wchar)
        {
            projection.write(R"(#include <wchar.h>

typedef char cppwin32_wchar_abi[(sizeof(wchar_t) == sizeof(uint16_t) && (wchar_t)-1 == UINT16_MAX) ? 1 : -1];
)");
        }
        projection.write(R"(
#ifndef CPPWIN32_C99_API
#define CPPWIN32_C99_API __declspec(dllimport)
#endif

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

)");
        types.write(projection);
        projection.write(header.flush_to_string());
        projection.write("#ifdef __cplusplus\n}\n#endif\n");
        types.write_constants(projection);
        save_import_projection(selection, projection, stubs, output, direct_coff);
    }
}
