#pragma once
#include "Composition.CompositionObject.g.h"

namespace winrt::test_component_fast::Composition::implementation
{
    struct CompositionObject : CompositionObjectT<CompositionObject>
    {
        CompositionObject(Composition::Compositor const& compositor);

        void Close();
        Composition::Compositor Compositor();
        void StartAnimationGroup();
        winrt::event_token Changed(Windows::Foundation::EventHandler<Windows::Foundation::IInspectable> const& handler);
        void Changed(winrt::event_token const& token);

    protected:

        Composition::Compositor m_compositor{ nullptr };
        winrt::event<Windows::Foundation::EventHandler<Windows::Foundation::IInspectable>> m_changed;
    };
}
