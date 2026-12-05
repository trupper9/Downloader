#ifndef DOWNLOADER_APP_XAML_LOADER_H
#define DOWNLOADER_APP_XAML_LOADER_H

#include <string_view>

namespace Downloader {

// Reads a built-in XAML (RCDATA) and builds the element tree with XamlReader.
// Does not need the Visual Studio XAML compiler: the events are wired in code.
winrt::Microsoft::UI::Xaml::FrameworkElement loadXaml(int resourceId);

template <typename Element>
Element findElement(const winrt::Microsoft::UI::Xaml::FrameworkElement& root, std::wstring_view name)
{
    return root.FindName(winrt::hstring(name)).as<Element>();
}

}  // namespace Downloader

#endif  // DOWNLOADER_APP_XAML_LOADER_H
