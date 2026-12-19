#include "precomp.hpp"
#include "Requiring.h"

namespace winrt::Composable::implementation
{
    hstring Requiring::CallRequiredMethod()
    {
        // Calls the implementation of the outer object that composes this one, whose default calls RequiredMethod
        return overridable().RequiredMethod();
    }

    hstring Requiring::RequiringMethod()
    {
        return L"Requiring::RequiringMethod";
    }

    hstring Requiring::RequiredMethod()
    {
        return L"Requiring::RequiredMethod";
    }
}