#pragma once

#include "import_selection.h"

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
        static std::set<std::string_view> const reserved{
            "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
            "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const",
            "const_cast", "consteval", "constexpr", "constinit", "continue", "co_await", "co_return", "co_yield",
            "decltype", "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit",
            "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long",
            "mutable", "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator", "or", "or_eq",
            "private", "protected", "public", "register", "reinterpret_cast", "requires", "restrict", "return",
            "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch",
            "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union",
            "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
            "NULL", "ptrdiff_t", "size_t", "win32_imports",
        };
        auto const fixed_width = name.substr(0, 3) == "int" || name.substr(0, 4) == "uint";
        auto const limits = name.substr(0, 3) == "INT" || name.substr(0, 4) == "UINT";
        auto const suffix = [&](std::string_view value)
        {
            return name.size() >= value.size() && name.substr(name.size() - value.size()) == value;
        };
        return !(!import_identifier(name) || name.front() == '_' || name.find("__") != name.npos ||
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

    static bool is_c99_enum_integer(ElementType element)
    {
        return element >= ElementType::I1 && element <= ElementType::U8;
    }

    static TypeDef c99_associated_enum(CustomAttribute attribute, TypeDef context, std::string_view owner)
    {
        auto const args = attribute.Value();
        auto const& fixed = args.FixedArgs();
        auto const element = fixed.size() == 1 ? std::get_if<ElemSig>(&fixed.front().value) : nullptr;
        auto const name = element ? std::get_if<std::string_view>(&element->value) : nullptr;
        if (!name || !import_namespace(*name))
        {
            throw_invalid("Invalid C99 enum association in ", owner);
        }

        auto const& cache = context.get_database().get_cache();
        TypeDef result;
        if (name->find('.') != name->npos)
        {
            result = cache.find(*name);
        }
        else
        {
            result = cache.find(context.TypeNamespace(), *name);
            if (!result)
            {
                for (auto const& [ns, members] : cache.namespaces())
                {
                    if (auto match = cache.find(ns, *name); match && match.is_enum())
                    {
                        if (result)
                        {
                            throw_invalid("Ambiguous C99 enum association: ", *name, " in ", owner);
                        }
                        result = match;
                    }
                }
            }
        }
        if (!result || !result.is_enum() || is_nested(result) ||
            !supports_x64(get_attribute(result, import_metadata_namespace, "SupportedArchitectureAttribute")))
        {
            throw_invalid("Unsupported C99 enum association: ", *name, " in ", owner);
        }
        return result;
    }

    static std::string c99_enum_literal(Constant value)
    {
        return std::visit([](auto const& number) -> std::string
        {
            using T = std::decay_t<decltype(number)>;
            if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool> && !std::is_same_v<T, char16_t>)
            {
                if constexpr (std::is_unsigned_v<T>)
                {
                    return std::to_string(number) + "ULL";
                }
                else
                {
                    auto const signed_value = static_cast<int64_t>(number);
                    if (signed_value == (std::numeric_limits<int64_t>::min)())
                    {
                        return "(-9223372036854775807LL - 1)";
                    }
                    return std::to_string(signed_value) + "LL";
                }
            }
            throw_invalid("Expected an integral C99 enum constant");
        }, value.Value());
    }

    struct c99_import_types
    {
        struct member
        {
            std::string_view name;
            std::string base;
            size_t pointers;
            uint32_t count;
            bool needs_definition;
        };

        enum class definition_state { pending, writing, written };

        struct structure
        {
            TypeDef type;
            uint16_t pack{ 8 };
            std::vector<member> members;
            definition_state state{};
        };

        struct enum_constant
        {
            std::string_view alias;
            std::string literal;
        };

        std::set<std::string>& names;
        bool type_closure;
        std::map<std::string, structure, std::less<>> structures;
        std::map<std::string, TypeDef, std::less<>> enums;
        std::map<std::string_view, enum_constant> constants;
        std::vector<std::string_view> pending;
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
            for (auto field : type.FieldList())
            {
                if (!field.Flags().Literal())
                {
                    continue;
                }
                auto const name = field.Name();
                auto const value = field.Constant();
                if (!field.Flags().Static() || !value || static_cast<ElementType>(value.Type()) != underlying)
                {
                    throw_invalid("Unsupported C99 enum constant: ", alias, ".", name);
                }
                claim_c99_name(names, name, alias);
                constants.emplace(name, enum_constant{ entry->first, c99_enum_literal(value) });
            }
            return entry->first;
        }

        std::string base_name(import_type const& type, std::string_view owner, TypeDef context,
            CustomAttribute association = {})
        {
            if (!type.opaque)
            {
                if (type_closure && is_c99_enum_integer(type.element))
                {
                    if (type.enumeration)
                    {
                        return add_enum(type.enumeration, type.element, owner);
                    }
                    if (association)
                    {
                        auto const enumeration = c99_associated_enum(association, context, owner);
                        auto const underlying = enumeration.get_enum_definition().m_underlying_type;
                        if (is_c99_enum_integer(underlying) &&
                            (static_cast<unsigned>(underlying) ^ static_cast<unsigned>(type.element)) <= 1)
                        {
                            // An association can supply symbols without changing the ABI type's signedness.
                            auto const& alias = add_enum(enumeration, underlying, owner);
                            if (underlying == type.element)
                            {
                                return alias;
                            }
                        }
                    }
                }
                uses_wchar |= type.element == ElementType::Char;
                return std::string{ type.narrow_character ? "char" : c99_import_primitive(type.element) };
            }
            auto const alias = c99_type_name(type.opaque, owner);
            auto const [tag, inserted] = structures.try_emplace(alias, structure{ type.opaque, 8, {}, {} });
            if (inserted)
            {
                claim_c99_name(names, alias, owner);
                pending.push_back(tag->first);
            }
            else if (tag->second.type != type.opaque)
            {
                throw_invalid("C99 opaque type collision: ", alias, " in ", owner);
            }
            return alias;
        }

        void read_structure(structure& item)
        {
            auto const type = item.type;
            auto const qualified = std::string{ type.TypeNamespace() } + '.' + std::string{ type.TypeName() };
            if (type.Flags().Layout() != TypeLayout::SequentialLayout ||
                get_attribute(type, import_metadata_namespace, "NativeBitfieldAttribute"))
            {
                throw_invalid("Unsupported C99 structure layout: ", qualified);
            }
            auto const& layouts = type.get_database().ClassLayout;
            auto const layout = std::find_if(layouts.begin(), layouts.end(),
                [&](ClassLayout const& row) { return row.Parent() == type; });
            if (layout != layouts.end())
            {
                auto const pack = layout.PackingSize();
                if (layout.ClassSize() != 0 || (pack && (pack > 16 || (pack & (pack - 1)))))
                {
                    throw_invalid("Unsupported C99 packing or explicit size: ", qualified);
                }
                if (pack)
                {
                    item.pack = pack;
                }
            }

            std::set<std::string_view> field_names;
            auto const fields = type.FieldList();
            for (auto field = fields.first; field != fields.second; ++field)
            {
                if (field.Flags().Static())
                {
                    continue;
                }
                auto const name = field.Name();
                auto const owner = qualified + '.' + std::string{ name };
                auto const sig = field.Signature();
                auto const& signature = sig.Type();
                if (!usable_c99_name(name) || !field_names.insert(name).second || field.FieldMarshal() ||
                    sig.CustomMod().first != sig.CustomMod().second || signature.has_custom_modifiers() ||
                    get_attribute(field, import_metadata_namespace, "NativeBitfieldAttribute"))
                {
                    throw_invalid("Unsupported C99 structure field: ", owner);
                }
                uint32_t count{};
                if (signature.is_array())
                {
                    auto const& sizes = signature.array_sizes();
                    if (signature.array_rank() != 1 || sizes.size() != 1 || sizes.front() == 0 ||
                        !signature.is_zero_based_array())
                    {
                        throw_invalid("Unsupported C99 fixed array: ", owner);
                    }
                    count = sizes.front();
                }
                try
                {
                    std::vector<TypeDef> typedefs;
                    auto const abi = resolve_import_type(signature, typedefs, true);
                    if (abi.is_scalar(ElementType::Void))
                    {
                        throw_invalid("Structure field cannot have type void");
                    }
                    auto const association = get_attribute(field, import_metadata_namespace, "AssociatedEnumAttribute");
                    item.members.push_back({ name, base_name(abi, owner, type, association), abi.pointers, count,
                        abi.opaque && abi.pointers == 0 });
                }
                catch (std::invalid_argument const& e)
                {
                    throw_invalid(owner, ": ", e.what());
                }
            }
            if (item.members.empty())
            {
                throw_invalid("Cannot emit an empty C99 structure: ", qualified);
            }
        }

        void write_definition(writer& projection, std::string_view name, structure& item)
        {
            if (item.state == definition_state::written)
            {
                return;
            }
            if (item.state == definition_state::writing)
            {
                throw_invalid("Cyclic C99 structure layout: ", name);
            }
            item.state = definition_state::writing;
            for (auto const& field : item.members)
            {
                if (field.needs_definition)
                {
                    write_definition(projection, field.base, structures.at(field.base));
                }
            }
            projection.write("#pragma pack(push, %)\nstruct %\n{\n", static_cast<uint32_t>(item.pack), name);
            for (auto const& field : item.members)
            {
                if (structures.count(field.name) || enums.count(field.name) || constants.count(field.name))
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
            item.state = definition_state::written;
        }

        void collect_definitions()
        {
            for (size_t i = 0; i != pending.size(); ++i)
            {
                read_structure(structures.find(pending[i])->second);
            }
        }

        void write(writer& projection)
        {
            for (auto const& [name, type] : enums)
            {
                projection.write("typedef % %;\n", c99_import_primitive(type.get_enum_definition().m_underlying_type), name);
            }
            for (auto const& [name, type] : structures)
            {
                projection.write("typedef struct % %;\n", name, name);
            }
            projection.write("\n");
            if (type_closure)
            {
                for (auto& [name, item] : structures)
                {
                    write_definition(projection, name, item);
                }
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
        c99_import_types types{ names, type_closure, {}, {}, {}, {}, false };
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
                header.write("__declspec(dllimport) % __stdcall %(%);\n", sig.result, entry, sig.params);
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
