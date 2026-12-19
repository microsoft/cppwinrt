#include "pch.h"
#include "OverridesRequiredBase.h"

namespace winrt::test_component_base::implementation
{
    hstring OverridesRequiredBase::BaseMethod()
    {
        return L"OverridesRequiredBase::BaseMethod";
    }
    hstring OverridesRequiredBase::OverridableMethod()
    {
        return L"OverridesRequiredBase::OverridableMethod";
    }
    hstring OverridesRequiredBase::RequiredMethod()
    {
        return L"OverridesRequiredBase::RequiredMethod";
    }
}
