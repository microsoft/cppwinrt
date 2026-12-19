#include "pch.h"
#include "OverridesRequiredDerived.h"

namespace winrt::test_component_derived::implementation
{
    namespace
    {
        // An implementation type that composes the base class directly gets the same default implementations as this
        // component type, including those of the interface that the overridable interface requires
        struct ComposedOverridesRequired : test_component_base::OverridesRequiredBaseT<ComposedOverridesRequired>
        {
        };

        static_assert(std::is_same_v<decltype(std::declval<ComposedOverridesRequired const&>().OverridableMethod()), hstring>);
        static_assert(std::is_same_v<decltype(std::declval<ComposedOverridesRequired const&>().RequiredMethod()), hstring>);
    }

    hstring OverridesRequiredDerived::CallDefaults()
    {
        // The default implementations of the base class's overridable interface, and of the interface that it requires,
        // call the base class's implementations
        return BaseMethod() + L";" + OverridableMethod() + L";" + RequiredMethod();
    }
}
