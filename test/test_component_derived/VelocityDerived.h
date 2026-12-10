#pragma once
#include "VelocityDerived.g.h"

namespace winrt::test_component_derived::implementation
{
    struct VelocityDerived : VelocityDerivedT<VelocityDerived>
    {
        VelocityDerived() = default;

        void CallEnabledMembers();
    };
}
namespace winrt::test_component_derived::factory_implementation
{
    struct VelocityDerived : VelocityDerivedT<VelocityDerived, implementation::VelocityDerived>
    {
    };
}
