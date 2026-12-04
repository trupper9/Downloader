#include "pch.h"

#include "XamlLoader.h"

#include "Text.h"

#include <stdexcept>

namespace Downloader {

namespace {

std::string_view resourceBytes(int resourceId)
{
    const HMODULE module = GetModuleHandleW(nullptr);
    const HRSRC info = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
    if (info == nullptr) {
        throw std::runtime_error("XAML embutido não encontrado");
    }
    const HGLOBAL data = LoadResource(module, info);
    const auto* bytes = static_cast<const char*>(LockResource(data));
    return std::string_view(bytes, SizeofResource(module, info));
}

}  // namespace

winrt::Microsoft::UI::Xaml::FrameworkElement loadXaml(int resourceId)
{
    const std::wstring markup = dl::fromUtf8(resourceBytes(resourceId));
    return winrt::Microsoft::UI::Xaml::Markup::XamlReader::Load(winrt::hstring(markup))
        .as<winrt::Microsoft::UI::Xaml::FrameworkElement>();
}

}  // namespace Downloader
