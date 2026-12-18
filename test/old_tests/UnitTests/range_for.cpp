#include "pch.h"
#include "catch.hpp"

//
// These tests confirm that the C++/WinRT collections support range-based for loop iteration
// by providing the appropriate begin/end functions required by the C++ compiler.
//

using namespace winrt;
using namespace Windows::Foundation::Collections;

TEST_CASE("range_for,IIterable")
{
    IIterable<int> c = single_threaded_vector<int>({ 1, 2, 3 });
    std::vector<int> result;

    for (int i : c)
    {
        result.push_back(i);
    }

    REQUIRE(result[0] == 1);
    REQUIRE(result[1] == 2);
    REQUIRE(result[2] == 3);
}

TEST_CASE("range_for,IVector")
{
    IVector<int> c = single_threaded_vector<int>({ 1, 2, 3 });
    std::vector<int> result;

    for (int i : c)
    {
        result.push_back(i);
    }

    REQUIRE(result[0] == 1);
    REQUIRE(result[1] == 2);
    REQUIRE(result[2] == 3);
}

TEST_CASE("range_for,IVectorView")
{
    IVectorView<int> c = single_threaded_vector<int>({ 1, 2, 3 }).GetView();
    std::vector<int> result;

    for (int i : c)
    {
        result.push_back(i);
    }

    REQUIRE(result[0] == 1);
    REQUIRE(result[1] == 2);
    REQUIRE(result[2] == 3);
}

TEST_CASE("range_for,IIterable,IKeyValuePair")
{
    std::map<int, hstring> values
    {
        { 1, L"one"},
        { 2, L"two"},
        { 3, L"three"},
    };

    IIterable<IKeyValuePair<int32_t, hstring>> c = single_threaded_map<int32_t, hstring>(std::map<int, hstring>(values));
    std::map<int, hstring> result;

    for (IKeyValuePair<int32_t, hstring> i : c)
    {
        result[i.Key()] = i.Value();

        // Sneak in a structured binding test.
        auto const [key, value] = i;
        REQUIRE(key == i.Key());
        REQUIRE(value == i.Value());
    }

    REQUIRE(result == values);

    // Do it again with structured bindings.
    result.clear();

    for (auto&& [key, value] : c)
    {
        result[key] = value;
    }

    REQUIRE(result == values);
}

TEST_CASE("range_for,IMap")
{
    std::map<int, hstring> values
    {
        { 1, L"one" },
        { 2, L"two" },
        { 3, L"three" },
    };

    IMap<int32_t, hstring> c = single_threaded_map<int32_t, hstring>(std::map<int, hstring>(values));
    std::map<int, hstring> result;

    for (IKeyValuePair<int32_t, hstring> i : c)
    {
        result[i.Key()] = i.Value();
    }

    REQUIRE(result == values);

    // Do it again with structured bindings.
    result.clear();

    for (auto&& [key, value] : c)
    {
        result[key] = value;
    }

    REQUIRE(result == values);
}

TEST_CASE("range_for,IMapView")
{
    std::map<int, hstring> values
    {
        { 1, L"one" },
        { 2, L"two" },
        { 3, L"three" },
    };

    IMapView<int32_t, hstring> c = single_threaded_map<int32_t, hstring>(std::map<int, hstring>(values)).GetView();
    std::map<int, hstring> result;

    for (IKeyValuePair<int32_t, hstring> i : c)
    {
        result[i.Key()] = i.Value();
    }

    REQUIRE(result == values);

    // Do it again with structured bindings.
    result.clear();

    for (auto&& [key, value] : c)
    {
        result[key] = value;
    }

    REQUIRE(result == values);
}

namespace
{
    struct ObjectCollection : Windows::UI::Xaml::DependencyObjectCollectionT<ObjectCollection>
    {
    };

    struct Dictionary : Windows::UI::Xaml::ResourceDictionaryT<Dictionary>
    {
    };
}

// begin() returns an index-based fast_iterator over the most derived type that has GetAt (a vector, a vector view, a
// class that requires one, or an implementation type of such a class), and the collection's own iterator otherwise.
TEST_CASE("range_for,iterator type")
{
    using namespace Windows::Data::Json;
    using namespace Windows::UI::Xaml::Interop;
    using Windows::Foundation::IInspectable;

    static_assert(std::is_same_v<decltype(std::declval<IIterable<int32_t>>().begin()), IIterator<int32_t>>);
    static_assert(std::is_same_v<decltype(std::declval<IVector<int32_t>>().begin()), impl::fast_iterator<IVector<int32_t>>>);
    static_assert(std::is_same_v<decltype(std::declval<IVectorView<int32_t>>().begin()), impl::fast_iterator<IVectorView<int32_t>>>);
    static_assert(std::is_same_v<decltype(std::declval<IObservableVector<int32_t>>().begin()), impl::fast_iterator<IObservableVector<int32_t>>>);
    static_assert(std::is_same_v<decltype(std::declval<IMap<int32_t, hstring>>().begin()), IIterator<IKeyValuePair<int32_t, hstring>>>);
    static_assert(std::is_same_v<decltype(std::declval<IMapView<int32_t, hstring>>().begin()), IIterator<IKeyValuePair<int32_t, hstring>>>);
    static_assert(std::is_same_v<decltype(std::declval<IBindableIterable>().begin()), IBindableIterator>);
    static_assert(std::is_same_v<decltype(std::declval<IBindableVector>().begin()), impl::fast_iterator<IBindableVector>>);

    // A class whose default interface requires the iterable, and classes that require a map or a vector themselves
    static_assert(std::is_same_v<decltype(std::declval<PropertySet>().begin()), IIterator<IKeyValuePair<hstring, IInspectable>>>);
    static_assert(std::is_same_v<decltype(std::declval<JsonObject>().begin()), IIterator<IKeyValuePair<hstring, IJsonValue>>>);
    static_assert(std::is_same_v<decltype(std::declval<JsonArray>().begin()), impl::fast_iterator<JsonArray>>);

    // Implementation types of composable classes that require a vector or a map
    static_assert(std::is_same_v<decltype(std::declval<ObjectCollection>().begin()), impl::fast_iterator<ObjectCollection>>);
    static_assert(std::is_same_v<decltype(std::declval<Dictionary>().begin()), IIterator<IKeyValuePair<IInspectable, IInspectable>>>);

    // In class templates (generic interfaces and implementation types), begin() and end() are ordinary members, whose
    // address can be taken; elsewhere they're member templates, which need an empty template argument list for that
    static_assert(std::is_member_function_pointer_v<decltype(&IIterable<int32_t>::begin)>);
    static_assert(std::is_member_function_pointer_v<decltype(&IVector<int32_t>::end)>);
    static_assert(std::is_member_function_pointer_v<decltype(&ObjectCollection::begin)>);
    static_assert(std::is_member_function_pointer_v<decltype(&JsonArray::begin<>)>);

    JsonArray array;
    array.Append(JsonValue::CreateNumberValue(1));
    array.Append(JsonValue::CreateNumberValue(2));
    double sum{};

    for (IJsonValue value : array)
    {
        sum += value.GetNumber();
    }

    REQUIRE(sum == 3);
}
