#include "pch.h"

#include "TrayAnimator.h"

#include "resource.h"

#include <algorithm>
#include <array>

#pragma comment(lib, "advapi32.lib")

namespace Downloader {

namespace {

// Frame indexes, in the same order the icon generator writes them.
constexpr int FRAME_IDLE = 0;
constexpr int FRAME_FIRST_DOWNLOADING = 1;
constexpr int DOWNLOADING_FRAMES = 8;
constexpr int FRAME_COMPLETED = 9;
constexpr int FRAME_PAUSED = 10;
constexpr int FRAME_FAILED = 11;

constexpr std::chrono::milliseconds FRAME_INTERVAL{110};
constexpr std::chrono::seconds FLASH_DURATION{4};

constexpr std::array<std::pair<TrayFlash, int>, 3> FLASH_FRAMES = {{
    {TrayFlash::Completed, FRAME_COMPLETED},
    {TrayFlash::Paused, FRAME_PAUSED},
    {TrayFlash::Failed, FRAME_FAILED},
}};

constexpr const wchar_t* PERSONALIZE_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
constexpr const wchar_t* TASKBAR_LIGHT_VALUE = L"SystemUsesLightTheme";

// The taskbar follows "SystemUsesLightTheme" (not the apps theme).
bool taskbarUsesLightTheme()
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, PERSONALIZE_KEY, TASKBAR_LIGHT_VALUE, RRF_RT_REG_DWORD,
                                        nullptr, &value, &size);

    return status == ERROR_SUCCESS && value != 0;
}

int trayIconSize()
{
    return GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
}

int flashFrameOf(TrayFlash flash)
{
    for (const auto& [kind, frame] : FLASH_FRAMES) {
        if (kind == flash) {
            return frame;
        }
    }

    return FRAME_IDLE;
}

}  // namespace

TrayAnimator::TrayAnimator(TrayIcon& tray)
    : m_tray(tray)
{
    m_timer = winrt::Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread().CreateTimer();
    m_timer.Interval(FRAME_INTERVAL);
    m_timer.Tick([this](auto&&, auto&&) { tick(); });
    m_tray.onThemeChanged([this] { refreshTheme(); });
    refreshTheme();
}

TrayAnimator::~TrayAnimator()
{
    // A destructor must not throw; the icons are freed with the process anyway.
    try {
        m_timer.Stop();
        m_tray.onThemeChanged(nullptr);
        clearCache();
    } catch (...) {
        return;
    }
}

void TrayAnimator::setDownloading(bool downloading)
{
    if (downloading == m_downloading) {
        return;
    }

    m_downloading = downloading;
    m_timer.Start();
    tick();
}

void TrayAnimator::flash(TrayFlash flash)
{
    m_flashFrame = flashFrameOf(flash);
    m_flashUntil = Clock::now() + FLASH_DURATION;
    m_timer.Start();
    tick();
}

void TrayAnimator::refreshTheme()
{
    const bool light = taskbarUsesLightTheme();
    const int size = trayIconSize();

    if (light == m_lightTheme && size == m_iconSize && !m_icons.empty()) {
        return;
    }

    m_lightTheme = light;
    m_iconSize = size;
    clearCache();
    const int current = m_shownFrame;
    m_shownFrame = -1;
    showFrame(std::max(current, FRAME_IDLE));
}

void TrayAnimator::tick()
{
    if (m_flashFrame && Clock::now() < m_flashUntil) {
        showFrame(*m_flashFrame);
        return;
    }

    m_flashFrame.reset();

    if (m_downloading) {
        showFrame(FRAME_FIRST_DOWNLOADING + m_animationStep);
        m_animationStep = (m_animationStep + 1) % DOWNLOADING_FRAMES;

        return;
    }

    showFrame(FRAME_IDLE);
    m_timer.Stop();
}

void TrayAnimator::showFrame(int frame)
{
    if (frame == m_shownFrame) {
        return;
    }

    m_shownFrame = frame;
    m_tray.setIcon(iconFor(frame));
}

HICON TrayAnimator::iconFor(int frame)
{
    const auto cached = m_icons.find(frame);

    if (cached != m_icons.end()) {
        return cached->second;
    }

    int base = IDI_TRAY_DARK_BASE;

    if (m_lightTheme) {
        base = IDI_TRAY_LIGHT_BASE;
    }

    auto *const icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(base + frame),
                                                    IMAGE_ICON, m_iconSize, m_iconSize, 0));
    m_icons.emplace(frame, icon);

    return icon;
}

void TrayAnimator::clearCache()
{
    for (const auto& [frame, icon] : m_icons) {
        DestroyIcon(icon);
    }

    m_icons.clear();
}

}  // namespace Downloader
