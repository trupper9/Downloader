#include "pch.h"

#include "CaptureWindow.h"

#include "Dialogs.h"
#include "ExternalRequest.h"
#include "PartFile.h"
#include "Remote.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "XamlLoader.h"
#include "resource.h"

#include <filesystem>

namespace Downloader {

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 660;
constexpr int WINDOW_HEIGHT = 300;
constexpr std::wstring_view WINDOW_TITLE = L"Informação do arquivo de download";
constexpr std::wstring_view SEPARATOR = L"  ·  ";

std::wstring textOf(const Controls::TextBox& box)
{
    return dl::trim(std::wstring(box.Text()));
}

std::wstring initialFileName(const dl::NewDownload& proposal)
{
    if (!proposal.fileName.empty()) {
        return dl::sanitizeFileName(proposal.fileName);
    }
    return dl::sanitizeFileName(dl::fileNameFromUrl(proposal.url));
}

std::wstring sizeDescription(const dl::RemoteFile& file)
{
    std::wstring text = L"Tamanho desconhecido";
    if (file.totalSize) {
        text = L"Tamanho: " + dl::formatBytes(*file.totalSize);
    }
    if (!file.rangeable) {
        text += std::wstring(SEPARATOR) + L"o servidor não permite dividir em conexões nem retomar";
    }
    return text;
}

std::wstring categoryFromName(const dl::Settings& settings, const std::wstring& fileName)
{
    const std::optional<dl::Category> category = dl::categoryFor(settings, fileName);
    if (!category) {
        return std::wstring(dl::GENERAL_CATEGORY);
    }
    return category->name;
}

}  // namespace

CaptureWindow::CaptureWindow(dl::NewDownload proposal, const dl::Settings& settings, HICON icon, Callbacks callbacks)
    : m_proposal(std::move(proposal)), m_settings(settings), m_callbacks(std::move(callbacks))
{
    m_root = loadXaml(IDR_CAPTURE_WINDOW_XAML);
    m_window.Content(m_root);
    openWithoutFlash(m_window, m_root);
    bindElements();
    configureWindow(icon);
    fillCategories();

    const std::wstring fileName = initialFileName(m_proposal);
    m_categoryPicked = !m_proposal.category.empty();
    std::wstring category = m_proposal.category;
    if (category.empty()) {
        category = categoryFromName(m_settings, fileName);
    }
    m_url.Text(m_proposal.url);
    applyCategory(category);
    setPath(dl::joinPath(dl::directoryFor(m_settings, category), fileName));
    if (!m_proposal.directory.empty()) {
        setPath(dl::joinPath(m_proposal.directory, fileName));
    }
    probeServer();
}

CaptureWindow::~CaptureWindow()
{
    *m_alive = false;
}

void CaptureWindow::show()
{
    bringToFront(m_window);
}

void CaptureWindow::close()
{
    closeWithoutFlash(m_window);
}

void CaptureWindow::bindElements()
{
    m_url = findElement<Controls::TextBox>(m_root, L"CaptureUrl");
    m_category = findElement<Controls::ComboBox>(m_root, L"CaptureCategory");
    m_path = findElement<Controls::TextBox>(m_root, L"CapturePath");
    m_info = findElement<Controls::TextBlock>(m_root, L"CaptureInfo");
    m_busy = findElement<Controls::ProgressRing>(m_root, L"CaptureBusy");

    findElement<Controls::Button>(m_root, L"CaptureStart").Click([this](auto&&, auto&&) { submit(true); });
    findElement<Controls::Button>(m_root, L"CaptureLater").Click([this](auto&&, auto&&) { submit(false); });
    findElement<Controls::Button>(m_root, L"CaptureCancel").Click([this](auto&&, auto&&) { close(); });
    findElement<Controls::Button>(m_root, L"CaptureBrowse").Click([this](auto&&, auto&&) { browse(); });
    m_path.TextChanged([this](auto&&, auto&&) {
        if (!m_updating) {
            m_pathEdited = true;
        }
    });
    // Trocar a categoria leva o arquivo para a pasta dela.
    m_category.SelectionChanged([this](auto&&, auto&&) {
        if (m_updating) {
            return;
        }
        m_categoryPicked = true;
        setPath(dl::joinPath(dl::directoryFor(m_settings, selectedCategory()), currentFileName()));
    });
}

void CaptureWindow::configureWindow(HICON icon)
{
    using winrt::Microsoft::UI::Windowing::OverlappedPresenter;
    m_window.Title(WINDOW_TITLE);
    m_window.ExtendsContentIntoTitleBar(true);
    m_window.SetTitleBar(findElement<winrt::Microsoft::UI::Xaml::UIElement>(m_root, L"CaptureTitleBar"));
    const OverlappedPresenter presenter = OverlappedPresenter::Create();
    presenter.IsResizable(false);
    presenter.IsMaximizable(false);
    presenter.IsMinimizable(false);
    presenter.IsAlwaysOnTop(true);
    m_window.AppWindow().SetPresenter(presenter);
    setWindowIcon(m_window, icon);
    resizeForDpi(m_window, WINDOW_WIDTH, WINDOW_HEIGHT);
    centerOnScreen(m_window);
    m_glass = std::make_unique<GlassBackdrop>(m_window, m_root);
    m_glass->apply(m_settings);
    m_window.Closed([this](auto&&, auto&&) { m_callbacks.closed(this); });
}

void CaptureWindow::fillCategories()
{
    m_category.Items().Append(winrt::box_value(winrt::hstring(dl::GENERAL_CATEGORY)));
    for (const dl::Category& category : m_settings.categories) {
        m_category.Items().Append(winrt::box_value(winrt::hstring(category.name)));
    }
}

// A consulta ao servidor roda fora da thread da janela e volta para ela só para mostrar o resultado.
winrt::fire_and_forget CaptureWindow::probeServer()
{
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = m_window.DispatcherQueue();
    const std::wstring url = m_proposal.url;
    const std::vector<std::wstring> headers = m_proposal.headers;
    co_await winrt::resume_background();
    const dl::HttpSession session{std::wstring(dl::DEFAULT_USER_AGENT)};
    const dl::ProbeResult result = dl::probeRemote(session, url, headers);
    co_await wil::resume_foreground(queue);
    const std::shared_ptr<bool> living = alive.lock();
    if (!living || !*living) {
        co_return;
    }
    showRemoteInfo(result);
}

void CaptureWindow::showRemoteInfo(const dl::ProbeResult& result)
{
    m_busy.IsActive(false);
    m_busy.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);
    if (!result.file) {
        m_info.Text(L"Não foi possível consultar o servidor (" + result.error + L"). Dá para tentar baixar mesmo assim.");
        return;
    }
    m_info.Text(sizeDescription(*result.file));
    // O nome sugerido pelo servidor vale mais que o tirado da URL, a não ser que você já tenha mexido.
    if (m_pathEdited || !m_proposal.fileName.empty()) {
        return;
    }
    applyFileName(result.file->suggestedName);
}

void CaptureWindow::applyFileName(const std::wstring& fileName)
{
    std::wstring category = selectedCategory();
    if (!m_categoryPicked) {
        category = categoryFromName(m_settings, fileName);
        applyCategory(category);
    }
    setPath(dl::joinPath(dl::directoryFor(m_settings, category), fileName));
}

void CaptureWindow::applyCategory(const std::wstring& category)
{
    m_updating = true;
    m_category.SelectedIndex(0);
    for (uint32_t i = 0; i < m_category.Items().Size(); ++i) {
        if (winrt::unbox_value<winrt::hstring>(m_category.Items().GetAt(i)) == category) {
            m_category.SelectedIndex(static_cast<int32_t>(i));
        }
    }
    m_updating = false;
}

std::wstring CaptureWindow::selectedCategory() const
{
    const auto selected = m_category.SelectedItem();
    if (!selected) {
        return std::wstring(dl::GENERAL_CATEGORY);
    }
    return std::wstring(winrt::unbox_value<winrt::hstring>(selected));
}

std::wstring CaptureWindow::currentFileName() const
{
    return std::filesystem::path(textOf(m_path)).filename().wstring();
}

void CaptureWindow::setPath(const std::wstring& path)
{
    m_updating = true;
    m_path.Text(path);
    m_updating = false;
}

void CaptureWindow::submit(bool startNow)
{
    const std::wstring url = textOf(m_url);
    const std::filesystem::path path(textOf(m_path));
    if (!isWebUrl(url) || path.filename().empty()) {
        m_info.Text(L"Confira a URL e o caminho do arquivo.");
        return;
    }
    dl::NewDownload download = m_proposal;
    // Cookies e cabeçalhos do navegador só valem para o endereço que ele mandou.
    if (url != m_proposal.url) {
        download.headers.clear();
    }
    download.url = url;
    download.category = selectedCategory();
    download.directory = path.parent_path().wstring();
    download.fileName = path.filename().wstring();
    download.startNow = startNow;
    m_callbacks.submit(download);
    close();
}

void CaptureWindow::browse()
{
    const std::optional<std::wstring> chosen = pickSaveFile(windowHandle(m_window), textOf(m_path));
    if (!chosen) {
        return;
    }
    m_pathEdited = true;
    setPath(*chosen);
}

}  // namespace Downloader
