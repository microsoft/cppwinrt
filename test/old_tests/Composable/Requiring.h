#pragma once

#include "Requiring.g.h"

namespace winrt::Composable::implementation
{
    struct Requiring : RequiringT<Requiring>
    {
        Requiring() = default;

        hstring CallRequiredMethod();
        hstring RequiringMethod();
        hstring RequiredMethod();
    };
}

namespace winrt::Composable::factory_implementation
{
    struct Requiring : RequiringT<Requiring, implementation::Requiring>
    {
    };
}