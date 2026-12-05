#ifndef DOWNLOADER_CORE_LOCALIZATION_H
#define DOWNLOADER_CORE_LOCALIZATION_H

#include <format>
#include <string>
#include <string_view>
#include <vector>

namespace dl {

// Language used when the Windows one has no translation, and the base of every translation: a key
// missing in a language shows in English.
constexpr std::wstring_view DEFAULT_LANGUAGE = L"en-US";

struct LanguageInfo {
    std::wstring tag;   // "pt-BR"
    std::wstring name;  // "Português (Brasil)", in the language itself
};

// Languages built into the executable: LANG resources listed in src/Lang/Languages.rc.
std::vector<LanguageInfo> availableLanguages();

// The first Windows display language that has a translation (pt-PT uses pt-BR, es-MX uses es).
// With none, English.
std::wstring systemLanguage();

// Changes the text language; empty (or a language that does not exist) follows Windows.
// Call it before opening windows: screens already built do not change.
void useLanguage(const std::wstring& tag);
std::wstring currentLanguage();

// Text of the key in the current language (the key itself if no language has it).
std::wstring tr(std::string_view key);

// Text with {} fields filled by std::format. A translation with wrong fields shows the
// raw text instead of crashing the app.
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
