#pragma once
#include "OverridesRequiredBase.g.h"

namespace winrt::test_component_base::implementation
{
    struct OverridesRequiredBase : OverridesRequiredBaseT<OverridesRequiredBase>
    {
        OverridesRequiredBase() = default;

        hstring BaseMethod();
        hstring OverridableMethod();
        hstring RequiredMethod();
    };
}
namespace winrt::test_component_base::factory_implementation
{
    struct OverridesRequiredBase : OverridesRequiredBaseT<OverridesRequiredBase, implementation::OverridesRequiredBase>
    {
    };
}
