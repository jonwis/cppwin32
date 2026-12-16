#pragma once

#include "import_selection.h"

namespace cppwin32
{
    static bool usable_cpp_import_name(std::string_view name)
    {
        static std::set<std::string_view> const keywords{
            "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
            "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept", "const",
            "const_cast", "consteval", "constexpr", "constinit", "continue", "co_await", "co_return", "co_yield",
            "decltype", "default", "delete", "do", "double", "dynamic_cast", "else", "enum", "explicit",
            "export", "extern", "false", "float", "for", "friend", "goto", "if", "inline", "int", "long",
            "mutable", "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator", "or", "or_eq",
            "private", "protected", "public", "register", "reinterpret_cast", "requires", "return",
            "short", "signed", "sizeof", "static", "static_assert", "static_cast", "struct", "switch",
            "template", "this", "thread_local", "throw", "true", "try", "typedef", "typeid", "typename", "union",
            "unsigned", "using", "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
            "NULL",
        };
        return import_identifier(name) && name.find("__") == name.npos && !keywords.count(name);
    }

    static bool is_import_enum_integer(ElementType element)
    {
        return element >= ElementType::I1 && element <= ElementType::U8;
    }

    static TypeDef import_associated_enum(CustomAttribute attribute, TypeDef context, std::string_view owner,
        std::string_view language)
    {
        auto const args = attribute.Value();
        auto const& fixed = args.FixedArgs();
        auto const element = fixed.size() == 1 ? std::get_if<ElemSig>(&fixed.front().value) : nullptr;
        auto const name = element ? std::get_if<std::string_view>(&element->value) : nullptr;
        if (!name || !import_namespace(*name))
        {
            throw_invalid("Invalid ", language, " enum association in ", owner);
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
                            throw_invalid("Ambiguous " + std::string{ language } + " enum association: ", *name, " in ", owner);
                        }
                        result = match;
                    }
                }
            }
        }
        if (!result || !result.is_enum() || is_nested(result) ||
            !supports_x64(get_attribute(result, import_metadata_namespace, "SupportedArchitectureAttribute")))
        {
            throw_invalid("Unsupported " + std::string{ language } + " enum association: ", *name, " in ", owner);
        }
        return result;
    }

    struct import_enum_type
    {
        TypeDef type;
        ElementType element{};
    };

    static import_enum_type find_import_enum(import_type const& type, TypeDef context, CustomAttribute association,
        std::string_view owner, std::string_view language)
    {
        if (type.opaque || !is_import_enum_integer(type.element))
        {
            return {};
        }
        if (type.enumeration)
        {
            return { type.enumeration, type.element };
        }
        if (association)
        {
            auto const enumeration = import_associated_enum(association, context, owner, language);
            auto const underlying = enumeration.get_enum_definition().m_underlying_type;
            // Consecutive metadata tags pair the signed and unsigned forms of each width.
            if (is_import_enum_integer(underlying) &&
                (static_cast<unsigned>(underlying) ^ static_cast<unsigned>(type.element)) <= 1)
            {
                return { enumeration, underlying };
            }
        }
        return {};
    }

    static std::string import_enum_literal(Constant value)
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
            else
            {
                throw_invalid("Expected an integral import enum constant");
            }
        }, value.Value());
    }

    template <typename Visit>
    static void visit_import_enum_members(TypeDef type, ElementType underlying, std::string_view alias,
        std::string_view language, Visit visit)
    {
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
                throw_invalid("Unsupported " + std::string{ language } + " enum constant: ", alias, ".", name);
            }
            visit(name, import_enum_literal(value));
        }
    }

    struct import_structure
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

        TypeDef type;
        uint16_t pack{ 8 };
        std::vector<member> members;
        definition_state state{};
    };

    struct import_structures
    {
        std::map<std::string, import_structure, std::less<>> items;
        std::vector<std::string_view> pending;

        bool add(std::string const& alias, TypeDef type, std::string_view owner, std::string_view language)
        {
            auto const [tag, inserted] = items.try_emplace(alias, import_structure{ type, 8, {}, {} });
            if (inserted)
            {
                pending.push_back(tag->first);
            }
            else if (tag->second.type != type)
            {
                throw_invalid(std::string{ language } + " opaque type collision: ", alias, " in ", owner);
            }
            return inserted;
        }

        template <typename UsableName, typename RenderType>
        void collect(std::string_view language, UsableName usable_name, RenderType render_type)
        {
            for (size_t i = 0; i != pending.size(); ++i)
            {
                auto& item = items.find(pending[i])->second;
                auto const type = item.type;
                auto const qualified = std::string{ type.TypeNamespace() } + '.' + std::string{ type.TypeName() };
                if (type.Flags().Layout() != TypeLayout::SequentialLayout ||
                    get_attribute(type, import_metadata_namespace, "NativeBitfieldAttribute"))
                {
                    throw_invalid("Unsupported ", language, " structure layout: ", qualified);
                }
                auto const& layouts = type.get_database().ClassLayout;
                auto const layout = std::find_if(layouts.begin(), layouts.end(),
                    [&](ClassLayout const& row) { return row.Parent() == type; });
                if (layout != layouts.end())
                {
                    auto const pack = layout.PackingSize();
                    if (layout.ClassSize() != 0 || (pack && (pack > 16 || (pack & (pack - 1)))))
                    {
                        throw_invalid("Unsupported ", language, " packing or explicit size: ", qualified);
                    }
                    if (pack)
                    {
                        item.pack = pack;
                    }
                }

                std::set<std::string_view> field_names;
                for (auto field : type.FieldList())
                {
                    if (field.Flags().Static())
                    {
                        continue;
                    }
                    auto const name = field.Name();
                    auto const owner = qualified + '.' + std::string{ name };
                    auto const sig = field.Signature();
                    auto const& signature = sig.Type();
                    if (!usable_name(name) || !field_names.insert(name).second || field.FieldMarshal() ||
                        sig.CustomMod().first != sig.CustomMod().second || signature.has_custom_modifiers() ||
                        get_attribute(field, import_metadata_namespace, "NativeBitfieldAttribute"))
                    {
                        throw_invalid("Unsupported ", language, " structure field: ", owner);
                    }
                    uint32_t count{};
                    if (signature.is_array())
                    {
                        auto const& sizes = signature.array_sizes();
                        if (signature.array_rank() != 1 || sizes.size() != 1 || sizes.front() == 0 ||
                            !signature.is_zero_based_array())
                        {
                            throw_invalid("Unsupported ", language, " fixed array: ", owner);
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
                        item.members.push_back({ name, render_type(abi, owner, type, association), abi.pointers, count,
                            abi.opaque && abi.pointers == 0 });
                    }
                    catch (std::invalid_argument const& e)
                    {
                        throw_invalid(owner, ": ", e.what());
                    }
                }
                if (item.members.empty())
                {
                    throw_invalid("Cannot emit an empty ", language, " structure: ", qualified);
                }
            }
        }

        template <typename Write>
        void write(std::string_view language, Write write_definition)
        {
            auto const emit = [&](auto const& self, std::string const& name, import_structure& item) -> void
            {
                using state = import_structure::definition_state;
                if (item.state == state::written)
                {
                    return;
                }
                if (item.state == state::writing)
                {
                    throw_invalid("Cyclic ", language, " structure layout: ", name);
                }
                item.state = state::writing;
                for (auto const& field : item.members)
                {
                    if (field.needs_definition)
                    {
                        self(self, field.base, items.at(field.base));
                    }
                }
                write_definition(name, item);
                item.state = state::written;
            };
            for (auto& [name, item] : items)
            {
                emit(emit, name, item);
            }
        }
    };
}
