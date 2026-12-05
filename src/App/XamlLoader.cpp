#include "pch.h"

#include "XamlLoader.h"

#include "Localization.h"
#include "Text.h"

#include <stdexcept>

namespace Downloader {

namespace {

constexpr std::wstring_view KEY_OPEN = L"[[";
constexpr std::wstring_view KEY_CLOSE = L"]]";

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

// The text goes inside an XML attribute.
std::wstring escapedForXml(const std::wstring& text)
{
    std::wstring result;
    result.reserve(text.size());

    for (const wchar_t c : text) {
        switch (c) {
        case L'&':
            result += L"&amp;";
            break;
        case L'<':
            result += L"&lt;";
            break;
        case L'>':
            result += L"&gt;";
            break;
        case L'"':
            result += L"&quot;";
            break;
        case L'\n':
            result += L"&#10;";
            break;
        default:
            result += c;
            break;
        }
    }

    return result;
}

// Replaces each [[key]] with the text in the current language.
std::wstring translated(std::wstring markup)
{
    size_t open = markup.find(KEY_OPEN);

    while (open != std::wstring::npos) {
        const size_t close = markup.find(KEY_CLOSE, open);

        if (close == std::wstring::npos) {
            break;
        }

        const std::wstring key = markup.substr(open + KEY_OPEN.size(), close - open - KEY_OPEN.size());
        const std::wstring text = escapedForXml(dl::tr(dl::toUtf8(key)));

        markup.replace(open, close + KEY_CLOSE.size() - open, text);
        open = markup.find(KEY_OPEN, open + text.size());
    }

    return markup;
}

}  // namespace

winrt::Microsoft::UI::Xaml::FrameworkElement loadXaml(int resourceId)
{
    const std::wstring markup = translated(dl::fromUtf8(resourceBytes(resourceId)));

    return winrt::Microsoft::UI::Xaml::Markup::XamlReader::Load(winrt::hstring(markup))
        .as<winrt::Microsoft::UI::Xaml::FrameworkElement>();
}

}  // namespace Downloader
