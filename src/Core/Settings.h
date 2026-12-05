#ifndef DOWNLOADER_CORE_SETTINGS_H
#define DOWNLOADER_CORE_SETTINGS_H

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace dl {

constexpr int DEFAULT_MAX_CONCURRENT = 3;
constexpr int MIN_CONCURRENT = 1;
constexpr int MAX_CONCURRENT = 16;
constexpr int SETTINGS_DEFAULT_CONNECTIONS = 8;
constexpr int DEFAULT_RETRY_ATTEMPTS = 10;  // 0 = tentar para sempre
constexpr int DEFAULT_RETRY_SECONDS = 5;
constexpr uint64_t DEFAULT_QUOTA_MEGABYTES = 200;
constexpr int DEFAULT_QUOTA_HOURS = 5;
constexpr int DEFAULT_PROXY_PORT = 8080;

// Teclas que, seguradas ao clicar num link, mudam a captura do navegador (bits combináveis).
constexpr int KEY_NONE = 0;
constexpr int KEY_ALT = 1;
constexpr int KEY_CTRL = 2;
constexpr int KEY_SHIFT = 4;

constexpr int DEFAULT_BACKGROUND_OPACITY = 30;  // % do fundo sólido por cima do vidro

// Link que já está na lista: perguntar, numerar o novo arquivo,
// sobrepor o arquivo existente, ou mostrar o existente (concluído) / retomá-lo.
enum class DuplicatePolicy { Ask, Rename, Overwrite, ShowExisting };
enum class AppTheme { System, Light, Dark };
enum class ProxyMode { System, None, Http, Socks };

struct Category {
    std::wstring name;
    std::vector<std::wstring> extensions;  // sem ponto, minúsculas: "zip", "rar"
    std::wstring directory;
};

struct ServerConnections {
    std::wstring host;  // aceita curinga: *.exemplo.com
    int connections = 1;
};

struct SiteLogin {
    std::wstring site;  // host ou host/caminho; aceita curinga
    std::wstring user;
    std::wstring password;  // em memória em texto; no disco protegida pelo Windows (DPAPI)
};

struct Settings {
    // Geral
    bool startWithWindows = false;
    std::wstring language;     // "pt-BR", "es"...; vazio = o idioma do Windows
    bool checkUpdates = true;  // procurar versões novas ao abrir e a cada poucas horas
    bool watchClipboard = false;
    int preventCaptureKeys = KEY_ALT;
    int forceCaptureKeys = KEY_ALT | KEY_SHIFT;
    bool captureContextMenu = false;  // "Salvar como" do menu do botão direito do navegador

    // Tipos de arquivo
    std::vector<std::wstring> captureExtensions;
    std::vector<std::wstring> ignoredSites;

    // Salvar
    std::wstring defaultDirectory;  // categoria "Geral"
    std::vector<Category> categories;
    std::wstring tempDirectory;  // vazio = partes ficam ao lado do arquivo final
    bool useServerTime = false;

    // Downloads
    bool showCompletedWindow = true;
    bool showProgressWindow = true;  // abrir a janela de progresso ao iniciar um download
    DuplicatePolicy duplicates = DuplicatePolicy::Ask;
    std::wstring manualUserAgent;
    int retryAttempts = DEFAULT_RETRY_ATTEMPTS;
    int retrySeconds = DEFAULT_RETRY_SECONDS;
    int maxConcurrent = DEFAULT_MAX_CONCURRENT;
    uint64_t speedLimitBytes = 0;

    // Conexão
    int connectionsPerDownload = SETTINGS_DEFAULT_CONNECTIONS;
    std::vector<ServerConnections> serverConnections;
    bool quotaEnabled = false;
    uint64_t quotaMegabytes = DEFAULT_QUOTA_MEGABYTES;
    int quotaHours = DEFAULT_QUOTA_HOURS;

    // Sons
    bool playSounds = true;
    std::wstring completedSound;  // vazio = som padrão do Windows
    std::wstring failedSound;

    // Aparência (como no Windows Terminal: vidro acrílico + fundo com opacidade ajustável)
    AppTheme theme = AppTheme::System;
    bool acrylicEnabled = true;
    int backgroundOpacity = DEFAULT_BACKGROUND_OPACITY;
    bool glassWhenInactive = true;  // manter o vidro com a janela fora de foco

    // Rede e contas
    std::vector<SiteLogin> logins;
    ProxyMode proxyMode = ProxyMode::System;
    std::wstring proxyHost;
    int proxyPort = DEFAULT_PROXY_PORT;
};

Settings defaultSettings();
Settings loadSettings(const std::wstring& path);
bool saveSettings(const std::wstring& path, const Settings& settings);

// Regras derivadas das configurações.
std::wstring extensionOf(const std::wstring& fileName);  // "Video.MP4" -> "mp4"
std::optional<Category> categoryFor(const Settings& settings, const std::wstring& fileName);
std::optional<Category> categoryNamed(const Settings& settings, const std::wstring& name);
std::wstring directoryFor(const Settings& settings, const std::wstring& categoryName);
int connectionsFor(const Settings& settings, const std::wstring& url);
std::optional<SiteLogin> loginFor(const Settings& settings, const std::wstring& url);
bool isIgnoredSite(const Settings& settings, const std::wstring& url);
bool isCapturedType(const Settings& settings, const std::wstring& fileName);
bool hostMatches(const std::wstring& host, const std::wstring& pattern);  // "*.a.com" casa "x.a.com"
std::wstring hostOf(const std::wstring& url);

// Listas separadas por espaço: "ZIP RAR 7Z".
std::vector<std::wstring> splitWords(const std::wstring& text);
std::wstring joinWords(const std::vector<std::wstring>& words);

}  // namespace dl

#endif  // DOWNLOADER_CORE_SETTINGS_H
