#pragma once
#include "OverridesRequiredDerived.g.h"

namespace winrt::test_component_derived::implementation
{
    struct OverridesRequiredDerived : OverridesRequiredDerivedT<OverridesRequiredDerived>
    {
        OverridesRequiredDerived() = default;

        hstring CallDefaults();
    };
}
namespace winrt::test_component_derived::factory_implementation
{
    struct OverridesRequiredDerived : OverridesRequiredDerivedT<OverridesRequiredDerived, implementation::OverridesRequiredDerived>
    {
    };
}
