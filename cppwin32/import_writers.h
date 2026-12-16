#pragma once

#include "import_selection.h"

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

    static void write_cpp_imports(import_selection const& selection, std::filesystem::path const& output, bool direct_coff)
    {
        constexpr std::string_view arg_prefix = "arg";
        std::set<std::pair<std::string_view, std::string>> public_names;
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
            if (!public_names.emplace(ns, name).second ||
                (item.delay && !public_names.emplace(ns, "Is" + std::string{ name } + "Present").second))
            {
                throw_invalid("Projected name collision: ", qualified);
            }
            auto const sig = render_import_signature(item.signature, render_type,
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
                write_import_fallback(stubs, *item.delay, arg_prefix, "~0ull");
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
        for (auto const& [ns, name] : opaque_types)
        {
            projection.write("namespace win32::@ { struct %; }\n", ns, name);
        }
        projection.write("\n");
        projection.write(header.flush_to_string());
        save_import_projection(selection, projection, stubs, output, direct_coff);
    }
}
