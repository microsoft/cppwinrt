#include "pch.h"

// A parameter named auto_revoke hides winrt::auto_revoke, as it does on master
#pragma warning(push)
#pragma warning(disable: 4459)
#include "winrt/test_component.ParameterNames.h"
#pragma warning(pop)

using namespace winrt;
using namespace Windows::Foundation;
using namespace test_component::ParameterNames;

namespace
{
    template <typename T>
    void check_parameter_names()
    {
        STATIC_REQUIRE(std::is_same_v<decltype(std::declval<T const&>().Method(0)), void>);
        STATIC_REQUIRE(std::is_same_v<decltype(std::declval<T const&>().Forward(0)), void>);
        STATIC_REQUIRE(std::is_same_v<decltype(std::declval<T const&>().Changed(auto_revoke, std::declval<EventHandler<int32_t> const&>())), IParameterNames::Changed_revoker>);
        STATIC_REQUIRE(std::is_same_v<decltype(std::declval<T const&>().Updated(auto_revoke, std::declval<EventHandler<int32_t> const&>())), IParameterNames::Updated_revoker>);
        STATIC_REQUIRE(std::is_same_v<decltype(std::declval<T const&>().Revoked(auto_revoke, std::declval<EventHandler<int32_t> const&>())), IParameterNames::Revoked_revoker>);
    }
}

// Metadata can give a parameter any name, including check_abi, which the generated method bodies call; R or
// winrt_impl_revoker, which would be natural names for the template parameter of the generated auto_revoke overloads; and
// winrt_impl_as and auto_revoke, which the forwarders of require_X use. IRequiresParameterNames calls the members of
// IParameterNames through require_IParameterNames.
TEST_CASE("parameter_names")
{
    check_parameter_names<IParameterNames>();
    check_parameter_names<IRequiresParameterNames>();
}