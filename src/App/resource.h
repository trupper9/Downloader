#ifndef DOWNLOADER_APP_RESOURCE_H
#define DOWNLOADER_APP_RESOURCE_H

// O ícone de menor id vira o ícone do .exe no Explorer.
#define IDI_APP_ICON 1

// Telas em XAML embutidas no executável e carregadas com XamlReader em tempo de execução.
#define IDR_MAIN_WINDOW_XAML 101
#define IDR_DOWNLOAD_ROW_XAML 102
#define IDR_CAPTURE_WINDOW_XAML 103
#define IDR_SETTINGS_WINDOW_XAML 104
#define IDR_COMPLETED_WINDOW_XAML 105
#define IDR_DUPLICATE_WINDOW_XAML 106
#define IDR_PROGRESS_WINDOW_XAML 107
#define IDR_UPDATE_OFFER_WINDOW_XAML 108
#define IDR_UPDATE_PROGRESS_WINDOW_XAML 109

// Quadros do ícone da bandeja (gerados em TrayIcons.rc2):
// id = base do tema + índice do quadro.
#define IDI_TRAY_DARK_BASE 200
#define IDI_TRAY_LIGHT_BASE 300

#endif  // DOWNLOADER_APP_RESOURCE_H
