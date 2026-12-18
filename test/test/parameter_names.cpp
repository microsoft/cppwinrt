#include "pch.h"
#include "winrt/test_component.ParameterNames.h"

using namespace winrt;
using namespace Windows::Foundation;
using namespace test_component::ParameterNames;

// Metadata can give a parameter any name, including check_abi, which the generated method bodies call, and R, a common
// name for a template parameter, which the generated auto_revoke overloads have.
TEST_CASE("parameter_names")
{
    STATIC_REQUIRE(std::is_same_v<decltype(std::declval<IParameterNames const&>().Method(0)), void>);
    STATIC_REQUIRE(std::is_same_v<decltype(std::declval<IParameterNames const&>().Changed(auto_revoke, std::declval<EventHandler<int32_t> const&>())), IParameterNames::Changed_revoker>);
}
