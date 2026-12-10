#include "pch.h"
#include "VelocityDerived.h"

namespace winrt::test_component_derived::implementation
{
    template <typename Call>
    constexpr bool can_call(Call)
    {
        return std::is_invocable_v<Call, VelocityDerived&>;
    }

    void VelocityDerived::CallEnabledMembers()
    {
        EnabledMethod();
        EnabledOverridable();
        EnabledProtected();

        // The members of the base class's always disabled interfaces aren't available. The calls are checked in this
        // member function, where protected members are accessible.
        static_assert(can_call([](auto& self) -> decltype(self.EnabledProtected()) {}));
        static_assert(!can_call([](auto& self) -> decltype(self.DisabledMethod()) {}));
        static_assert(!can_call([](auto& self) -> decltype(self.DisabledOverridable()) {}));
        static_assert(!can_call([](auto& self) -> decltype(self.DisabledProtected()) {}));
    }
}
