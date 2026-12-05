#ifndef DOWNLOADER_APP_APP_H
#define DOWNLOADER_APP_APP_H

#include "MainWindow.h"
#include "Pipe.h"

#include <memory>

namespace Downloader {

// WinUI Application without the XAML compiler. The metadata provider forwards to the
// WinUI controls provider, which is what XamlReader needs to build the screens.
struct App : winrt::Microsoft::UI::Xaml::ApplicationT<App, winrt::Microsoft::UI::Xaml::Markup::IXamlMetadataProvider> {
    void OnLaunched(const winrt::Microsoft::UI::Xaml::LaunchActivatedEventArgs& args);

    winrt::Microsoft::UI::Xaml::Markup::IXamlType GetXamlType(const winrt::Windows::UI::Xaml::Interop::TypeName& type);
    winrt::Microsoft::UI::Xaml::Markup::IXamlType GetXamlType(const winrt::hstring& fullName);
    winrt::com_array<winrt::Microsoft::UI::Xaml::Markup::XmlnsDefinition> GetXmlnsDefinitions();

private:
    void startPipe(MainWindow* window);
    void softenFocusVisuals();
    winrt::Microsoft::UI::Xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider& controlsProvider();

    winrt::Microsoft::UI::Xaml::XamlTypeInfo::XamlControlsXamlMetaDataProvider m_controlsProvider{nullptr};
    std::unique_ptr<MainWindow> m_window;
    dl::PipeServer m_pipe;
};

}  // namespace Downloader

#endif  // DOWNLOADER_APP_APP_H
