#pragma once
#include "VelocityBase.g.h"

namespace winrt::test_component_base::implementation
{
    struct VelocityBase : VelocityBaseT<VelocityBase>
    {
        VelocityBase() = default;

        void EnabledMethod();
        void EnabledOverridable();
        void EnabledProtected();
    };
}
namespace winrt::test_component_base::factory_implementation
{
    struct VelocityBase : VelocityBaseT<VelocityBase, implementation::VelocityBase>
    {
    };
}
