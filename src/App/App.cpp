#include "pch.h"

#include "App.h"

#include "ExternalRequest.h"

namespace Downloader {

namespace {

// Hands the request to the window thread; the queued callback holds only pointers.
void queueRequest(const winrt::Microsoft::UI::Dispatching::DispatcherQueue& queue, MainWindow* window,
                  const std::string& message)
{
    const auto shared = std::make_shared<const std::string>(message);
    queue.TryEnqueue([window, shared] { window->handleExternal(*shared); });
}

}  // namespace

void App::OnLaunched([[maybe_unused]] const winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs& args)
{
    const auto trace = PerfTrace::startAtProcessCreation(L"main");
    Resources().MergedDictionaries().Append(winrt::Microsoft::UI::Xaml::Controls::XamlControlsResources());
    softenFocusVisuals();
    perfMark(trace, L"WinUI resources");
    m_window = std::make_unique<MainWindow>(trace);
    perfMark(trace, L"built");

    startPipe(m_window.get());

    // "show" opens the window; "tray" (opened by the browser) stays in the tray only; "add" opens the capture.
    m_window->handleExternal(commandLineRequest());
}

// Requests from other instances and from the browser arrive on the pipe thread, which must not
// get an exception back: a request that cannot be queued (out of memory) is dropped.
void App::startPipe(MainWindow* window)
{
    m_pipe.start([window, queue = window->dispatcher()](const std::string& message) {
        try {
            queueRequest(queue, window, message);
        } catch (...) {
            return;
        }
    });
}

// The default focus outline (white and thick) draws too much attention on the glass. It is still
// there for keyboard users, only thin and see-through.
void App::softenFocusVisuals()
{
    using winrt::Microsoft::UI::Xaml::Media::SolidColorBrush;
    constexpr winrt::Windows::UI::Color SOFT_FOCUS{.A = 0x70, .R = 0x9A, .G = 0x9A, .B = 0x9A};
    constexpr winrt::Windows::UI::Color NO_FOCUS{.A = 0x00, .R = 0x00, .G = 0x00, .B = 0x00};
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
