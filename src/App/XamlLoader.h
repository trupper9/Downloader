#ifndef DOWNLOADER_APP_XAML_LOADER_H
#define DOWNLOADER_APP_XAML_LOADER_H

#include <string_view>

namespace Downloader {

// Lê um XAML embutido (RCDATA) e monta a árvore de elementos com XamlReader.
// Não precisa do compilador de XAML do Visual Studio: os eventos são ligados no código.
winrt::Microsoft::UI::Xaml::FrameworkElement loadXaml(int resourceId);

template <typename Element>
Element findElement(const winrt::Microsoft::UI::Xaml::FrameworkElement& root, std::wstring_view name)
{
    return root.FindName(winrt::hstring(name)).as<Element>();
}

}  // namespace Downloader

#endif  // DOWNLOADER_APP_XAML_LOADER_H
