#pragma once

#include "CustomNested.g.h"

namespace winrt::Component::implementation
{
    // A nested implements type in the implements list gives the component type its root, and so m_inner
    struct CustomNestedStringable : implements<CustomNestedStringable, Windows::Foundation::IStringable, composing>
    {
        CustomNestedStringable() = default;

        // Composes Composable.Base itself, for a component type that constructs through this constructor, which its _base
        // inherits, instead of through the _base's own constructors
        explicit CustomNestedStringable(int32_t)
        {
            impl::call_factory<Composable::Base, Composable::IBaseFactory>([&](Composable::IBaseFactory const& f)
            {
                [[maybe_unused]] auto instance = f.CreateInstanceWithName(L"CustomNestedStringable", *this, this->m_inner);
            });
        }

        hstring ToString() const
        {
            return L"CustomNested";
        }
    };

    struct CustomNested : CustomNestedT<CustomNested, CustomNestedStringable>
    {
        // Composes Composable.Base through the _base's constructor that takes a name, which the constructors that the _base
        // inherits from the nested implements type don't take over
        CustomNested()
            : base_type(L"CustomNested")
        {
        }

        explicit CustomNested(int32_t value)
            : CustomNestedT<CustomNested, CustomNestedStringable>(value)
        {
        }

        hstring CallVirtualMethod();
    };
}

namespace winrt::Component::factory_implementation
{
    struct CustomNested : CustomNestedT<CustomNested, implementation::CustomNested>
    {
    };
}