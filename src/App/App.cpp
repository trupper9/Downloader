#include "pch.h"

#include "App.h"

#include "ExternalRequest.h"

namespace Downloader {

void App::OnLaunched(const winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs&)
{
    const auto trace = PerfTrace::startAtProcessCreation(L"principal");
    Resources().MergedDictionaries().Append(winrt::Microsoft::UI::Xaml::Controls::XamlControlsResources());
    softenFocusVisuals();
    perfMark(trace, L"recursos do WinUI");
    m_window = std::make_unique<MainWindow>(trace);
    perfMark(trace, L"construída");

    // Requests from other instances and from the browser arrive on the pipe thread.
    MainWindow* window = m_window.get();
    const auto queue = window->dispatcher();
    m_pipe.start([window, queue](const std::string& message) {
        queue.TryEnqueue([window, message] { window->handleExternal(message); });
    });

    // "show" opens the window; "tray" (opened by the browser) stays in the tray only; "add" opens the capture.
    window->handleExternal(commandLineRequest());
}

// The default focus outline (white and thick) draws too much attention on the glass. It is still
// there for keyboard users, only thin and see-through.
void App::softenFocusVisuals()
{
    using winrt::Microsoft::UI::Xaml::Media::SolidColorBrush;
    constexpr winrt::Windows::UI::Color SOFT_FOCUS{0x70, 0x9A, 0x9A, 0x9A};
    constexpr winrt::Windows::UI::Color NO_FOCUS{0x00, 0x00, 0x00, 0x00};
    Resources().Insert(winrt::box_value(L"SystemControlFocusVisualPrimaryBrush"), SolidColorBrush(SOFT_FOCUS));
    Resources().Insert(winrt::box_value(L"SystemControlFocusVisualSecondaryBrush"), SolidColorBrush(NO_FOCUS));
}

winrt::Microsoft::UI::Xaml::Markup::IXamlType App::GetXamlType(const winrt::Windows::UI::Xaml::Interop::TypeName& type)
{
    return controlsProvider().GetXamlType(type);
}

winrt::Microsoft::UI::Xaml::Markup::IXamlType App::GetXamlType(const winrt::hstring& fullName)
{
    return controlsProvider().GetXamlType(fullName);
}

winrt::com_array<winrt::Microsoft::UI::Xaml::Markup::XmlnsDefinition> App::GetXmlnsDefinitions()
{
    return controlsProvider().GetXmlnsDefinitions();
}

winrt::Microsoft::UI::Xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider& App::controlsProvider()
{
    if (!m_controlsProvider) {
        m_controlsProvider = winrt::Microsoft::UI::Xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider();
    }

    return m_controlsProvider;
}

}  // namespace Downloader
