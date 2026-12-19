#include "pch.h"
#include "CustomNested.h"

namespace winrt::Component::implementation
{
    hstring CustomNested::CallVirtualMethod()
    {
        // The base class's members reach the composed object, although the nested implements type's root holds it
        return VirtualMethod();
    }
}