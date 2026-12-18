#include "pch.h"
#include "winrt/test_component.Collisions.h"

using namespace winrt;
using namespace Windows::Foundation;
using namespace test_component::Collisions;

namespace
{
    template <typename T, typename = void>
    struct can_register_changed : std::false_type {};

    template <typename T>
    struct can_register_changed<T, std::void_t<decltype(std::declval<T const&>().Changed(std::declval<EventHandler<int32_t> const&>()))>> : std::true_type {};

    template <typename T, typename = void>
    struct can_revoke_changed : std::false_type {};

    template <typename T>
    struct can_revoke_changed<T, std::void_t<decltype(std::declval<T const&>().Changed(auto_revoke, std::declval<EventHandler<int32_t> const&>()))>> : std::true_type {};
}

// IMoreEvents has a Changed event with the same handler type as that of IEvents, which it requires, so registering a
// handler with it is ambiguous, with or without auto_revoke, rather than silently choosing one of the events.
TEST_CASE("interface_collisions")
{
    STATIC_REQUIRE(can_register_changed<IEvents>::value);
    STATIC_REQUIRE(can_revoke_changed<IEvents>::value);
    STATIC_REQUIRE(!can_register_changed<IMoreEvents>::value);
    STATIC_REQUIRE(!can_revoke_changed<IMoreEvents>::value);
}
