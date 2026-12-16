#pragma once

#include "import_selection.h"

namespace cppwin32
{
    static std::string_view c99_import_primitive(ElementType type)
    {
        switch (type)
        {
        case ElementType::Void: return "void";
        case ElementType::Char:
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

    static void claim_c99_name(std::set<std::string>& names, std::string_view name, std::string_view owner)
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
        if (!import_identifier(name) || name.front() == '_' || name.find("__") != name.npos ||
            name.substr(0, 9) == "cppwin32_" || name.substr(0, 9) == "CPPWIN32_" || reserved.count(name) ||
            (fixed_width && suffix("_t")) || (limits && (suffix("_MIN") || suffix("_MAX") || suffix("_C"))) ||
            name == "PTRDIFF_MIN" || name == "PTRDIFF_MAX" || name == "SIG_ATOMIC_MIN" || name == "SIG_ATOMIC_MAX" ||
            name == "SIZE_MAX" || name == "WCHAR_MIN" || name == "WCHAR_MAX" || name == "WINT_MIN" || name == "WINT_MAX")
        {
            throw_invalid("Reserved or invalid C99 identifier: ", name, " in ", owner);
        }
        if (!names.emplace(name).second)
        {
            throw_invalid("C99 name collision: ", name, " in ", owner);
        }
    }

    static void write_c99_imports(import_selection const& selection, std::filesystem::path const& output, bool direct_coff)
    {
        constexpr std::string_view arg_prefix = "cppwin32_arg";
        std::set<std::string> names{ selection.bootstrap.begin(), selection.bootstrap.end() };
        std::map<std::string, TypeDef> opaque_types;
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
            auto const sig = render_import_signature(item.signature, [&](import_type const& type)
            {
                if (!type.opaque)
                {
                    return std::string{ c99_import_primitive(type.element) };
                }
                auto const original = type.opaque.TypeName();
                auto const start = original.find_first_not_of('_');
                if (start == original.npos)
                {
                    throw_invalid("Unsupported C99 opaque type name: ", original, " in ", qualified);
                }
                auto const alias = std::string{ original.substr(start) } + "_t";
                auto const [tag, inserted] = opaque_types.emplace(alias, type.opaque);
                if (inserted)
                {
                    claim_c99_name(names, alias, qualified);
                }
                else if (tag->second != type.opaque)
                {
                    throw_invalid("C99 opaque type collision: ", alias, " in ", qualified);
                }
                return alias;
            }, arg_prefix, "void");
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
)", name, dll, entry, name, name, sig.result, name, sig.params, name, name, sig.args);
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

        writer projection;
        projection.write(import_header);
        projection.write(R"(#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#else
#include <stdbool.h>
#endif

)");
        for (auto const& [name, type] : opaque_types)
        {
            projection.write("typedef struct % %;\n", name, name);
        }
        projection.write("\n");
        projection.write(header.flush_to_string());
        projection.write("#ifdef __cplusplus\n}\n#endif\n");
        save_import_projection(selection, projection, stubs, output, direct_coff);
    }
}
