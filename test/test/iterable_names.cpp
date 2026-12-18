#include "pch.h"
#include "winrt/test_component.Iteration.h"

using namespace winrt;
using namespace Windows::Foundation::Collections;

// A class can't have a member with its own name, so an iterable class named begin only declares end()
TEST_CASE("iterable_names")
{
    STATIC_REQUIRE(std::is_same_v<decltype(std::declval<test_component::Iteration::begin>().end()), IIterator<int32_t>>);
}
