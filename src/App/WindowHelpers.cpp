#include "pch.h"

#include "WindowHelpers.h"

#include "resource.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <limits>
#include <memory>


namespace Downloader {

namespace {

constexpr UINT BASE_DPI = 96;
constexpr double MAX_CAPTURE_SCALE = 3.0;

int scale(int logical, UINT dpi)
{
    return MulDiv(logical, static_cast<int>(dpi), static_cast<int>(BASE_DPI));
}

struct TypeGlyph {
    std::wstring_view extension;
    std::wstring_view glyph;
};

constexpr std::wstring_view ELLIPSIS = L"\x2026";
// Slack for rounding between the measure and the drawing.
constexpr double SLOT_SAFETY = 1.0;

constexpr std::wstring_view DOCUMENT_GLYPH = L"\xE8A5";
constexpr std::wstring_view ARCHIVE_GLYPH = L"\xE7B8";
constexpr std::wstring_view PROGRAM_GLYPH = L"\xECAA";
constexpr std::wstring_view VIDEO_GLYPH = L"\xE714";
constexpr std::wstring_view AUDIO_GLYPH = L"\xE8D6";
constexpr std::wstring_view IMAGE_GLYPH = L"\xE91B";

// Segoe Fluent icons per file type: archive, program, video, audio and image.
constexpr std::array<TypeGlyph, 22> TYPE_GLYPHS = {{
    {L".zip", ARCHIVE_GLYPH}, {L".rar", ARCHIVE_GLYPH}, {L".7z", ARCHIVE_GLYPH}, {L".gz", ARCHIVE_GLYPH},
    {L".iso", ARCHIVE_GLYPH}, {L".exe", PROGRAM_GLYPH}, {L".msi", PROGRAM_GLYPH}, {L".msix", PROGRAM_GLYPH},
    {L".mp4", VIDEO_GLYPH}, {L".mkv", VIDEO_GLYPH}, {L".avi", VIDEO_GLYPH}, {L".mov", VIDEO_GLYPH},
    {L".webm", VIDEO_GLYPH}, {L".mp3", AUDIO_GLYPH}, {L".flac", AUDIO_GLYPH}, {L".wav", AUDIO_GLYPH},
    {L".ogg", AUDIO_GLYPH}, {L".m4a", AUDIO_GLYPH}, {L".jpg", IMAGE_GLYPH}, {L".png", IMAGE_GLYPH},
    {L".gif", IMAGE_GLYPH}, {L".webp", IMAGE_GLYPH},
}};

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

double textWidth(const Controls::TextBlock& model, const std::wstring& text)
{
    Controls::TextBlock probe;
    probe.FontSize(model.FontSize());
    probe.FontFamily(model.FontFamily());
    probe.FontWeight(model.FontWeight());
    probe.CharacterSpacing(model.CharacterSpacing());
    probe.Text(text);
    const float unbounded = std::numeric_limits<float>::infinity();
    probe.Measure({unbounded, unbounded});

    return probe.DesiredSize().Width;
}

// Keeps `keep` characters: half from the start and half from the end (the end gets what is left).
std::wstring cutMiddle(const std::wstring& text, size_t keep)
{
    const size_t tail = keep - keep / 2;
    const size_t head = keep - tail;

    return text.substr(0, head) + std::wstring(ELLIPSIS) + text.substr(text.size() - tail);
}

// Binary search for the biggest cut that fits the width.
std::wstring fitted(const Controls::TextBlock& block, const std::wstring& text, double width)
{
    if (width <= 0 || textWidth(block, text) <= width) {
        return text;
    }

    size_t low = 0;
    size_t high = text.size();

    while (low < high) {
        const size_t middle = (low + high + 1) / 2;

        if (textWidth(block, cutMiddle(text, middle)) <= width) {
            low = middle;
            continue;
        }

        high = middle - 1;
    }

    return cutMiddle(text, low);
}

std::wstring fullTextOf(const Controls::TextBlock& block)
{
    const auto tag = block.Tag();

    if (!tag) {
        return {};
    }

    return std::wstring(winrt::unbox_value<winrt::hstring>(tag));
}

// Width of the space the layout gave the field, which does not depend on the text in it (the width
// of the TextBlock itself follows the text and would shrink with every cut).
double slotWidth(const Controls::TextBlock& block)
{
    const auto slot = winrt::Microsoft::UI::Xaml::Controls::Primitives::LayoutInformation::GetLayoutSlot(block);
    const auto margin = block.Margin();

    return slot.Width - margin.Left - margin.Right - SLOT_SAFETY;
}

void retrim(const Controls::TextBlock& block)
{
    block.Text(fitted(block, fullTextOf(block), slotWidth(block)));
}

}  // namespace

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window)
{
    return winrt::Microsoft::UI::GetWindowFromWindowId(window.AppWindow().Id());
}

void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height)
{
    const UINT dpi = GetDpiForWindow(windowHandle(window));
    // Size of the content area (without the border): that is what the XAML fills and what the height fit measures.
    window.AppWindow().ResizeClient({scale(width, dpi), scale(height, dpi)});
}

void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window)
{
    using winrt::Microsoft::UI::Windowing::DisplayArea;
    using winrt::Microsoft::UI::Windowing::DisplayAreaFallback;
    const auto appWindow = window.AppWindow();
    const auto area = DisplayArea::GetFromWindowId(appWindow.Id(), DisplayAreaFallback::Nearest).WorkArea();
    const auto size = appWindow.Size();
    appWindow.Move({area.X + (area.Width - size.Width) / 2, area.Y + (area.Height - size.Height) / 2});
}

int workAreaHeight(const winrt::Microsoft::UI::Xaml::Window& window)
{
    using winrt::Microsoft::UI::Windowing::DisplayArea;
    using winrt::Microsoft::UI::Windowing::DisplayAreaFallback;
    const auto area = DisplayArea::GetFromWindowId(window.AppWindow().Id(), DisplayAreaFallback::Nearest).WorkArea();

    return MulDiv(area.Height, static_cast<int>(BASE_DPI), static_cast<int>(GetDpiForWindow(windowHandle(window))));
}

void setWindowIcon(const winrt::Microsoft::UI::Xaml::Window& window, HICON icon)
{
    window.AppWindow().SetIcon(winrt::Microsoft::UI::GetIconIdFromIcon(icon));
}

void bringToFront(const winrt::Microsoft::UI::Xaml::Window& window)
{
    const HWND handle = windowHandle(window);
    window.AppWindow().Show();

    if (IsIconic(handle)) {
        ShowWindow(handle, SW_RESTORE);
    }

    window.Activate();
    SetForegroundWindow(handle);
}

double captureScale()
{
    static const double value = [] {
        wchar_t text[16] = {};
        const DWORD length = GetEnvironmentVariableW(L"DOWNLOADER_UI_SCALE", text, 16);

        if (length == 0 || length >= 16) {
            return 1.0;
        }

        wchar_t* end = nullptr;
        const double parsed = std::wcstod(text, &end);

        if (end == text || *end != L'\0') {
            return 1.0;
        }

        return std::clamp(parsed, 1.0, MAX_CAPTURE_SCALE);
    }();

    return value;
}

HICON loadAppIcon()
{
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 0, 0,
                                         LR_DEFAULTSIZE | LR_SHARED));
}

std::wstring_view fileTypeGlyph(const std::wstring& fileName)
{
    std::wstring extension = std::filesystem::path(fileName).extension().wstring();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](wchar_t letter) { return static_cast<wchar_t>(std::towlower(letter)); });
    const auto found = std::find_if(TYPE_GLYPHS.begin(), TYPE_GLYPHS.end(),
                                    [&extension](const TypeGlyph& entry) { return entry.extension == extension; });

    if (found == TYPE_GLYPHS.end()) {
        return DOCUMENT_GLYPH;
    }

    return found->glyph;
}

void enableMiddleTrim(const Controls::TextBlock& block)
{
    block.TextWrapping(winrt::Microsoft::UI::Xaml::TextWrapping::NoWrap);
    block.TextTrimming(winrt::Microsoft::UI::Xaml::TextTrimming::None);
    // Redoes the cut when the space changes (window resized, wider column). Weak reference:
    // the event belongs to the field itself and must not keep it alive.
    const winrt::weak_ref<Controls::TextBlock> weak = block;
    const auto lastWidth = std::make_shared<double>(-1.0);
    block.LayoutUpdated([weak, lastWidth](auto&&, auto&&) {
        const Controls::TextBlock living = weak.get();

        if (!living) {
            return;
        }

        const double width = slotWidth(living);

        if (width == *lastWidth) {
            return;
        }

        *lastWidth = width;
        retrim(living);
    });
}

void setMiddleTrimmed(const Controls::TextBlock& block, const std::wstring& text)
{
    if (fullTextOf(block) == text && block.Tag()) {
        return;
    }

    block.Tag(winrt::box_value(winrt::hstring(text)));
    Controls::ToolTipService::SetToolTip(block, winrt::box_value(winrt::hstring(text)));
    retrim(block);
}

}  // namespace Downloader
