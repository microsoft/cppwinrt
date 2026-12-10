#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/Windows.UI.Xaml.Interop.h>

namespace TestSelectiveProjection
{
    void consume()
    {
        winrt::Windows::Foundation::Uri uri{ L"https://example.com/?a=b" };
        auto first = uri.QueryParsed().First();
        auto value = first.Current().Value();
        auto id = winrt::Windows::Foundation::GuidHelper::CreateNewGuid();

        winrt::Windows::Storage::Streams::InMemoryRandomAccessStream stream;
        auto input = stream.GetInputStreamAt(0);
        auto operation = input.ReadAsync(winrt::Windows::Storage::Streams::IBuffer{ nullptr }, 0,
            winrt::Windows::Storage::Streams::InputStreamOptions::None);

        winrt::Windows::UI::Composition::CompositionColorBrush brush{ nullptr };
        winrt::Windows::UI::Composition::CompositionBrush base = brush;
        auto name = winrt::xaml_typename<int>();
        auto architecture = winrt::Windows::System::ProcessorArchitecture::X64;

        (void)value;
        (void)id;
        (void)operation;
        (void)base;
        (void)name;
        (void)architecture;
    }
}
