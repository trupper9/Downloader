#include "pch.h"

#include "WindowHelpers.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cwctype>
#include <filesystem>
#include <limits>
#include <memory>

#include "Environment.h"
#include "resource.h"

namespace Downloader {

namespace {

constexpr UINT BASE_DPI = 96;
constexpr double MAX_CAPTURE_SCALE = 3.0;

int scale(int logical, UINT dpi)
{
    return MulDiv(logical, static_cast<int>(dpi), static_cast<int>(BASE_DPI));
}

struct TypeGlyph
{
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
    {.extension = L".zip", .glyph = ARCHIVE_GLYPH}, {.extension = L".rar", .glyph = ARCHIVE_GLYPH},
    {.extension = L".7z", .glyph = ARCHIVE_GLYPH},  {.extension = L".gz", .glyph = ARCHIVE_GLYPH},
    {.extension = L".iso", .glyph = ARCHIVE_GLYPH}, {.extension = L".exe", .glyph = PROGRAM_GLYPH},
    {.extension = L".msi", .glyph = PROGRAM_GLYPH}, {.extension = L".msix", .glyph = PROGRAM_GLYPH},
    {.extension = L".mp4", .glyph = VIDEO_GLYPH},   {.extension = L".mkv", .glyph = VIDEO_GLYPH},
    {.extension = L".avi", .glyph = VIDEO_GLYPH},   {.extension = L".mov", .glyph = VIDEO_GLYPH},
    {.extension = L".webm", .glyph = VIDEO_GLYPH},  {.extension = L".mp3", .glyph = AUDIO_GLYPH},
    {.extension = L".flac", .glyph = AUDIO_GLYPH},  {.extension = L".wav", .glyph = AUDIO_GLYPH},
    {.extension = L".ogg", .glyph = AUDIO_GLYPH},   {.extension = L".m4a", .glyph = AUDIO_GLYPH},
    {.extension = L".jpg", .glyph = IMAGE_GLYPH},   {.extension = L".png", .glyph = IMAGE_GLYPH},
    {.extension = L".gif", .glyph = IMAGE_GLYPH},   {.extension = L".webp", .glyph = IMAGE_GLYPH},
}};

namespace controls = winrt::Microsoft::UI::Xaml::Controls;

double textWidth(const controls::TextBlock& model, const std::wstring& text)
{
    controls::TextBlock const probe;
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
    const size_t tail = keep - (keep / 2);
    const size_t head = keep - tail;

    return text.substr(0, head) + std::wstring(ELLIPSIS) + text.substr(text.size() - tail);
}

// Binary search for the biggest cut that fits the width.
std::wstring fitted(const controls::TextBlock& block, const std::wstring& text, double width)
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

std::wstring fullTextOf(const controls::TextBlock& block)
{
    const auto tag = block.Tag();

    if (!tag) {
        return {};
    }

    return std::wstring(winrt::unbox_value<winrt::hstring>(tag));
}

// Width of the space the layout gave the field, which does not depend on the text in it (the width
// of the TextBlock itself follows the text and would shrink with every cut).
double slotWidth(const controls::TextBlock& block)
{
    const auto slot = winrt::Microsoft::UI::Xaml::Controls::Primitives::LayoutInformation::GetLayoutSlot(block);
    const auto margin = block.Margin();

    return slot.Width - margin.Left - margin.Right - SLOT_SAFETY;
}

void retrim(const controls::TextBlock& block)
{
    block.Text(fitted(block, fullTextOf(block), slotWidth(block)));
}

} // namespace

void runIfAlive(const std::weak_ptr<bool>& alive, const std::function<void()>& action)
{
    const std::shared_ptr<bool> living = alive.lock();

    if (!living || !*living) {
        return;
    }

    action();
}

void postIfAlive(const winrt::Microsoft::UI::Dispatching::DispatcherQueue& queue, const std::weak_ptr<bool>& alive,
                 std::function<void()> action)
{
    const auto shared = std::make_shared<const std::function<void()>>(std::move(action));
    queue.TryEnqueue([alive, shared] { runIfAlive(alive, *shared); });
}

HWND windowHandle(const winrt::Microsoft::UI::Xaml::Window& window)
{
    return winrt::Microsoft::UI::GetWindowFromWindowId(window.AppWindow().Id());
}

void resizeForDpi(const winrt::Microsoft::UI::Xaml::Window& window, int width, int height)
{
    const UINT dpi = GetDpiForWindow(windowHandle(window));
    // Size of the content area (without the border): that is what the XAML fills and what the height fit measures.
    window.AppWindow().ResizeClient({.Width = scale(width, dpi), .Height = scale(height, dpi)});
}

void centerOnScreen(const winrt::Microsoft::UI::Xaml::Window& window)
{
    using winrt::Microsoft::UI::Windowing::DisplayArea;
    using winrt::Microsoft::UI::Windowing::DisplayAreaFallback;
    const auto appWindow = window.AppWindow();
    const auto area = DisplayArea::GetFromWindowId(appWindow.Id(), DisplayAreaFallback::Nearest).WorkArea();
    const auto size = appWindow.Size();
    appWindow.Move({.X = area.X + ((area.Width - size.Width) / 2), .Y = area.Y + ((area.Height - size.Height) / 2)});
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
    HWND handle = windowHandle(window);
    window.AppWindow().Show();

    if (IsIconic(handle) != 0) {
        ShowWindow(handle, SW_RESTORE);
    }

    window.Activate();
    SetForegroundWindow(handle);
}

double captureScale()
{
    static const double value = [] {
        const std::wstring text = dl::environmentValue(L"DOWNLOADER_UI_SCALE");

        if (text.empty()) {
            return 1.0;
        }

        wchar_t* end = nullptr;
        const double parsed = std::wcstod(text.c_str(), &end);

        if (end != std::to_address(text.end())) {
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
    std::ranges::transform(extension, extension.begin(),
                           [](wchar_t letter) { return static_cast<wchar_t>(std::towlower(letter)); });
    const auto found = std::ranges::find_if(
        TYPE_GLYPHS, [&extension](const TypeGlyph& entry) { return entry.extension == extension; });

    if (found == TYPE_GLYPHS.end()) {
        return DOCUMENT_GLYPH;
    }

    return found->glyph;
}

void enableMiddleTrim(const controls::TextBlock& block)
{
    block.TextWrapping(winrt::Microsoft::UI::Xaml::TextWrapping::NoWrap);
    block.TextTrimming(winrt::Microsoft::UI::Xaml::TextTrimming::None);
    // Redoes the cut when the space changes (window resized, wider column). Weak reference:
    // the event belongs to the field itself and must not keep it alive.
    const winrt::weak_ref<controls::TextBlock> weak = block;
    const auto lastWidth = std::make_shared<double>(-1.0);
    block.LayoutUpdated([weak, lastWidth](auto&&, auto&&) {
        const controls::TextBlock living = weak.get();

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

void setMiddleTrimmed(const controls::TextBlock& block, const std::wstring& text)
{
    if (fullTextOf(block) == text && block.Tag()) {
        return;
    }

    block.Tag(winrt::box_value(winrt::hstring(text)));
    controls::ToolTipService::SetToolTip(block, winrt::box_value(winrt::hstring(text)));
    retrim(block);
}

} // namespace Downloader
