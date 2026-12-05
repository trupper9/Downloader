#include "pch.h"

#include "CaptureWindow.h"

#include "Dialogs.h"
#include "ExternalRequest.h"
#include "Localization.h"
#include "PartFile.h"
#include "Remote.h"
#include "Text.h"
#include "WindowHelpers.h"
#include "resource.h"

#include <filesystem>

namespace Downloader {

namespace {

namespace Controls = winrt::Microsoft::UI::Xaml::Controls;

constexpr int WINDOW_WIDTH = 660;
constexpr int WINDOW_HEIGHT = 300;
constexpr std::wstring_view SEPARATOR = L"  ·  ";

WindowShellOptions shellOptions()
{
    return {IDR_CAPTURE_WINDOW_XAML, dl::tr("capture.title"), L"CaptureTitleBar", WINDOW_WIDTH,
            WINDOW_HEIGHT, true, true};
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
    std::wstring text = dl::tr("capture.sizeUnknown");

    if (file.totalSize) {
        text = dl::trf("capture.size", dl::formatBytes(*file.totalSize));
    }

    if (!file.rangeable) {
        text += std::wstring(SEPARATOR) + dl::tr("capture.noRanges");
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

// O item mostra o nome traduzido e guarda o nome interno no Tag.
void appendCategory(const Controls::ComboBox& box, const std::wstring& name)
{
    const Controls::ComboBoxItem item;
    item.Content(winrt::box_value(winrt::hstring(dl::categoryLabel(name))));
    item.Tag(winrt::box_value(winrt::hstring(name)));
    box.Items().Append(item);
}

std::wstring categoryNameOf(const winrt::Windows::Foundation::IInspectable& item)
{
    return std::wstring(winrt::unbox_value<winrt::hstring>(item.as<Controls::ComboBoxItem>().Tag()));
}

}  // namespace

CaptureWindow::CaptureWindow(HICON icon, const dl::Settings& settings)
    : m_shell(shellOptions(), icon, settings), m_settings(settings)
{
    bindElements();
}

void CaptureWindow::open(const dl::NewDownload& proposal, const dl::Settings& settings, Submit submit,
                         const std::shared_ptr<PerfTrace>& trace)
{
    ++m_generation;
    m_proposal = proposal;
    m_settings = settings;
    m_submit = std::move(submit);
    m_pathEdited = false;
    m_categoryPicked = !proposal.category.empty();
    m_shell.applyAppearance(settings);
    fillCategories();

    const std::wstring fileName = initialFileName(m_proposal);
    std::wstring category = m_proposal.category;

    if (category.empty()) {
        category = categoryFromName(m_settings, fileName);
    }

    setMiddleTrimmed(m_url, m_proposal.url);
    applyCategory(category);
    setPath(dl::joinPath(dl::directoryFor(m_settings, category), fileName));

    if (!m_proposal.directory.empty()) {
        setPath(dl::joinPath(m_proposal.directory, fileName));
    }

    m_busy.IsActive(true);
    m_busy.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Visible);
    showInfo(dl::tr("capture.querying"));
    perfMark(trace, L"dados preenchidos");
    m_focusStart = true;
    m_shell.present(trace);
    probeServer(m_generation);
}

void CaptureWindow::prewarm()
{
    m_shell.prewarm();
}

void CaptureWindow::onClosed(std::function<void()> callback)
{
    m_shell.onDismissed(std::move(callback));
}

void CaptureWindow::bindElements()
{
    m_url = m_shell.element<Controls::TextBlock>(L"CaptureUrl");
    m_name = m_shell.element<Controls::TextBlock>(L"CaptureName");
    m_icon = m_shell.element<Controls::FontIcon>(L"CaptureIcon");
    m_category = m_shell.element<Controls::ComboBox>(L"CaptureCategory");
    m_path = m_shell.element<Controls::TextBlock>(L"CapturePath");
    m_info = m_shell.element<Controls::TextBlock>(L"CaptureInfo");
    m_busy = m_shell.element<Controls::ProgressRing>(L"CaptureBusy");
    m_start = m_shell.element<Controls::Button>(L"CaptureStart");
    enableMiddleTrim(m_name);
    enableMiddleTrim(m_url);
    enableMiddleTrim(m_path);

    m_start.Click([this](auto&&, auto&&) { submit(true); });
    m_shell.element<Controls::Button>(L"CaptureLater").Click([this](auto&&, auto&&) { submit(false); });
    m_shell.element<Controls::Button>(L"CaptureCancel").Click([this](auto&&, auto&&) { close(); });
    // A janela é reaproveitada e, ao reaparecer, o WinUI devolve o foco ao último botão usado: sem
    // isto, depois de um "Baixar mais tarde" o Enter da captura seguinte adiaria em vez de iniciar.
    m_shell.window().Activated([this](auto&&, const winrt::Microsoft::UI::Xaml::WindowActivatedEventArgs& args) {
        if (!m_focusStart || args.WindowActivationState() == winrt::Microsoft::UI::Xaml::WindowActivationState::Deactivated) {
            return;
        }

        m_focusStart = false;
        focusStart();
    });

    m_shell.element<Controls::Button>(L"CaptureBrowse").Click([this](auto&&, auto&&) { browse(); });
    // Trocar a categoria leva o arquivo para a pasta dela.
    m_category.SelectionChanged([this](auto&&, auto&&) {
        if (m_updating) {
            return;
        }

        m_categoryPicked = true;
        setPath(dl::joinPath(dl::directoryFor(m_settings, selectedCategory()), currentFileName()));
    });
}

void CaptureWindow::fillCategories()
{
    m_updating = true;
    m_category.Items().Clear();
    appendCategory(m_category, std::wstring(dl::GENERAL_CATEGORY));

    for (const dl::Category& category : m_settings.categories) {
        appendCategory(m_category, category.name);
    }

    m_updating = false;
}

// A consulta ao servidor roda fora da thread da janela e volta para ela só para mostrar o resultado.
winrt::fire_and_forget CaptureWindow::probeServer(uint64_t generation)
{
    const std::weak_ptr<bool> alive = m_alive;
    const auto queue = m_shell.window().DispatcherQueue();
    const std::wstring url = m_proposal.url;
    const std::vector<std::wstring> headers = m_proposal.headers;

    co_await winrt::resume_background();
    const dl::HttpSession session{std::wstring(dl::DEFAULT_USER_AGENT)};
    const dl::ProbeResult result = dl::probeRemote(session, url, headers);

    co_await wil::resume_foreground(queue);
    const std::shared_ptr<bool> living = alive.lock();

    if (!living || !*living || generation != m_generation) {
        co_return;
    }

    showRemoteInfo(result);
}

void CaptureWindow::showRemoteInfo(const dl::ProbeResult& result)
{
    m_busy.IsActive(false);
    m_busy.Visibility(winrt::Microsoft::UI::Xaml::Visibility::Collapsed);

    if (!result.file) {
        showInfo(dl::trf("capture.probeFailed", result.error));
        return;
    }

    showInfo(sizeDescription(*result.file));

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
        if (categoryNameOf(m_category.Items().GetAt(i)) == category) {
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

    return categoryNameOf(selected);
}

std::wstring CaptureWindow::currentFileName() const
{
    return std::filesystem::path(m_pathValue).filename().wstring();
}

// O cabeçalho acompanha o destino: nome do arquivo e ícone do tipo.
void CaptureWindow::setPath(const std::wstring& path)
{
    m_updating = true;
    m_pathValue = path;
    setMiddleTrimmed(m_path, path);
    m_updating = false;

    const std::wstring fileName = std::filesystem::path(path).filename().wstring();
    setMiddleTrimmed(m_name, fileName);
    m_icon.Glyph(fileTypeGlyph(fileName));
}

void CaptureWindow::submit(bool startNow)
{
    // O link é só leitura: vale o que chegou do navegador, com os cookies e cabeçalhos dele.
    const std::filesystem::path path(dl::trim(m_pathValue));

    if (!isWebUrl(m_proposal.url) || path.filename().empty()) {
        showInfo(dl::tr("capture.invalid"));
        return;
    }

    dl::NewDownload download = m_proposal;
    download.category = selectedCategory();
    download.directory = path.parent_path().wstring();
    download.fileName = path.filename().wstring();
    download.startNow = startNow;
    m_submit(download);
    close();
}

// Até duas linhas reservadas; uma mensagem maior que isso aparece inteira na dica.
void CaptureWindow::showInfo(const std::wstring& text)
{
    m_info.Text(text);
    Controls::ToolTipService::SetToolTip(m_info, winrt::box_value(winrt::hstring(text)));
}

void CaptureWindow::focusStart()
{
    m_start.Focus(winrt::Microsoft::UI::Xaml::FocusState::Programmatic);
}

// Devolve o foco ao "Iniciar download" antes de esconder: é ele que o WinUI restaura na próxima vez.
void CaptureWindow::close()
{
    focusStart();
    m_shell.dismiss();
}

void CaptureWindow::browse()
{
    const std::optional<std::wstring> chosen = pickSaveFile(windowHandle(m_shell.window()), m_pathValue);

    if (!chosen) {
        return;
    }

    m_pathEdited = true;
    setPath(*chosen);
}

}  // namespace Downloader
