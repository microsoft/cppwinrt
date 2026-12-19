#include "pch.h"
#include "Composition.CompositionObject.h"
#include "Composition.CompositionObject.g.cpp"

namespace winrt::test_component_fast::Composition::implementation
{
    CompositionObject::CompositionObject(Composition::Compositor const& compositor) :
        m_compositor(compositor)
    {
    }

    void CompositionObject::Close()
    {
    }
    Compositor CompositionObject::Compositor()
    {
        return m_compositor;
    }
    void CompositionObject::StartAnimationGroup()
    {
    }
    winrt::event_token CompositionObject::Changed(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler)
    {
        return m_changed.add(handler);
    }
    void CompositionObject::Changed(winrt::event_token const& token)
    {
        m_changed.remove(token);
    }
}
