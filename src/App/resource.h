#ifndef DOWNLOADER_APP_RESOURCE_H
#define DOWNLOADER_APP_RESOURCE_H

// The icon with the lowest id becomes the .exe icon in Explorer.
#define IDI_APP_ICON 1

// XAML screens built into the executable and loaded with XamlReader at run time.
#define IDR_MAIN_WINDOW_XAML 101
#define IDR_DOWNLOAD_ROW_XAML 102
#define IDR_CAPTURE_WINDOW_XAML 103
#define IDR_SETTINGS_WINDOW_XAML 104
#define IDR_COMPLETED_WINDOW_XAML 105
#define IDR_DUPLICATE_WINDOW_XAML 106
#define IDR_PROGRESS_WINDOW_XAML 107
#define IDR_UPDATE_OFFER_WINDOW_XAML 108
#define IDR_UPDATE_PROGRESS_WINDOW_XAML 109
#define IDR_BROWSER_OFFER_WINDOW_XAML 110

// Tray icon frames (generated in TrayIcons.rc2):
// id = theme base + frame index.
#define IDI_TRAY_DARK_BASE 200
#define IDI_TRAY_LIGHT_BASE 300

#endif // DOWNLOADER_APP_RESOURCE_H
