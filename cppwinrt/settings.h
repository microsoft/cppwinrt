#pragma once

namespace cppwinrt
{
    struct settings_type
    {
        std::set<std::string> input;
        std::set<std::string> reference;

        std::string output_folder;
        bool base{};
        bool license{};
        std::string license_template;
        bool brackets{};
        bool verbose{};
        bool component{};
        std::string component_folder;
        std::string component_name;
        std::string component_pch;
        bool component_prefix{};
        bool component_overwrite{};
        std::string component_lib;
        bool component_opt{};
        bool component_ignore_velocity{};

        std::set<std::string> include;
        std::set<std::string> exclude;

        winmd::reader::filter projection_filter;
        winmd::reader::filter component_filter;

        bool fastabi{};
        std::map<winmd::reader::TypeDef, winmd::reader::TypeDef> fastabi_cache;

        // The namespace and name of every non-generic interface that another interface requires
        std::set<std::pair<std::string_view, std::string_view>> required_interfaces;

        // The namespace and name of every non-generic interface that a class's overridable interface requires, directly or
        // not, which the class implements as overridable too
        std::set<std::pair<std::string_view, std::string_view>> overridable_required_interfaces;

        bool modules{}; // Generate per-namespace C++20 module interface units (.ixx)

        std::set<std::string> module_include;
        std::set<std::string> module_exclude;
        winmd::reader::filter module_filter;
    };

    extern settings_type settings;
}
