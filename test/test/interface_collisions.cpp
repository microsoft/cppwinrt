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

    template <typename T, typename = void>
    struct can_call_close : std::false_type {};

    template <typename T>
    struct can_call_close<T, std::void_t<decltype(std::declval<T const&>().Close())>> : std::true_type {};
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

// IClose has a Close() with the same parameters as that of IClosable, which it requires, so calling Close() on it is
// ambiguous. pch.h includes Windows.Foundation.h, which defines IClosable's Close(), before this header declares IClose,
// so IClose's using-declarations merge a Close() whose return type is deduced with one whose return type isn't yet.
TEST_CASE("interface_collisions with a member from another namespace")
{
    STATIC_REQUIRE(!can_call_close<IClose>::value);
    STATIC_REQUIRE(can_call_close<IClosable>::value);
}