#ifndef DOWNLOADER_CORE_LOCALIZATION_H
#define DOWNLOADER_CORE_LOCALIZATION_H

#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace dl {

// Idioma usado quando o do Windows não tem tradução, e base de toda tradução: uma chave que
// falta num idioma aparece em inglês.
constexpr std::wstring_view DEFAULT_LANGUAGE = L"en-US";

struct LanguageInfo {
    std::wstring tag;   // "pt-BR"
    std::wstring name;  // "Português (Brasil)", no próprio idioma
};

// Idiomas embutidos no executável: recursos do tipo LANG listados em src/Lang/Languages.rc.
std::vector<LanguageInfo> availableLanguages();

// O primeiro idioma de interface do Windows que tem tradução (pt-PT usa o pt-BR, es-MX usa o es).
// Sem nenhum, inglês.
std::wstring systemLanguage();

// Troca o idioma dos textos; vazio (ou um idioma que não existe) segue o do Windows.
// Chame antes de abrir janelas: as telas já montadas não mudam.
void useLanguage(const std::wstring& tag);
std::wstring currentLanguage();

// Texto da chave no idioma atual (a própria chave se nenhum idioma a tiver).
std::wstring tr(std::string_view key);

// Texto com campos {} preenchidos por std::format. Uma tradução com campos errados mostra o
// texto cru em vez de derrubar o app.
template <typename... Args>
std::wstring trf(std::string_view key, const Args&... args)
{
    const std::wstring pattern = tr(key);

    try {
        return std::vformat(pattern, std::make_wformat_args(args...));
    } catch (const std::format_error&) {
        return pattern;
    }
}

}  // namespace dl

#endif  // DOWNLOADER_CORE_LOCALIZATION_H
