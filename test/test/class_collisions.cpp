#include "pch.h"
// Included before test_component.Collisions.h, so that the return types of the Close() of IOtherClose and IOtherClose2
// are deduced before Closer is defined
#include "winrt/test_component.CollisionsOther.h"
#include "winrt/test_component.Collisions.h"

using namespace winrt;
using namespace Windows::Foundation;
using namespace test_component::Collisions;
using namespace test_component::CollisionsOther;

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

// EventSource has a Changed event with the same handler type from its default interface and from IOtherEvents, so
// registering a handler with it is ambiguous, with or without auto_revoke, rather than silently choosing one of the events.
TEST_CASE("class_collisions")
{
    STATIC_REQUIRE(can_register_changed<IOtherEvents>::value);
    STATIC_REQUIRE(can_revoke_changed<IOtherEvents>::value);
    STATIC_REQUIRE(!can_register_changed<EventSource>::value);
    STATIC_REQUIRE(!can_revoke_changed<EventSource>::value);
}

// Closer has Close() from its default interface ICloser (which also brings in that of IOtherClose), from IAnotherClose,
// and from IOtherClose2, so calling Close() on it is ambiguous. The return types of the Close() of IOtherClose and of
// IOtherClose2 are deduced before Closer is defined, and those of ICloser and IAnotherClose aren't yet.
TEST_CASE("class_collisions with members from another namespace")
{
    STATIC_REQUIRE(can_call_close<IAnotherClose>::value);
    STATIC_REQUIRE(can_call_close<IOtherClose2>::value);
    STATIC_REQUIRE(!can_call_close<ICloser>::value);
    STATIC_REQUIRE(!can_call_close<Closer>::value);
}

// FastCloser is a fast ABI class whose default interface requires IClosable, so it reaches IClosable through its default
// interface, once: calling Close() on it, and converting it to IClosable, aren't ambiguous.
TEST_CASE("class_collisions with a fast ABI class")
{
    STATIC_REQUIRE(can_call_close<FastCloser>::value);
    STATIC_REQUIRE(std::is_convertible_v<FastCloser, IClosable>);
}

// FastIterable is a fast ABI class whose default interface requires IIterable<int32_t>, and which implements
// IVector<int32_t> too. It still declares its own begin() and end(), which choose the index-based iterator because the
// class has GetAt, rather than inheriting those of its default interface, which can only use First().
TEST_CASE("class_collisions with a fast ABI iterable class")
{
    STATIC_REQUIRE(std::is_same_v<decltype(std::declval<FastIterable const&>().begin()), impl::fast_iterator<FastIterable>>);
    STATIC_REQUIRE(std::is_same_v<decltype(std::declval<FastIterable const&>().end()), impl::fast_iterator<FastIterable>>);
}
