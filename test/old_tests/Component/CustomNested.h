#pragma once

#include "CustomNested.g.h"

namespace winrt::Component::implementation
{
    // A nested implements type in the implements list gives the component type its root, and so m_inner
    struct CustomNestedStringable : implements<CustomNestedStringable, Windows::Foundation::IStringable, composing>
    {
        hstring ToString() const
        {
            return L"CustomNested";
        }
    };

    struct CustomNested : CustomNestedT<CustomNested, CustomNestedStringable>
    {
        CustomNested() = default;

        hstring CallVirtualMethod();
    };
}

namespace winrt::Component::factory_implementation
{
    struct CustomNested : CustomNestedT<CustomNested, implementation::CustomNested>
    {
    };
}