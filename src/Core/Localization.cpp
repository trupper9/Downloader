#include "Localization.h"

#include "Text.h"

#include <windows.h>

#include <algorithm>
#include <bit>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>

namespace dl {

namespace {

constexpr wchar_t RESOURCE_TYPE[] = L"LANG";
constexpr std::string_view TAG_KEY = "language.tag";
constexpr std::string_view NAME_KEY = "language.name";
constexpr std::string_view UTF8_BOM = "\xEF\xBB\xBF";
constexpr std::string_view BLANKS = " \t\r";
constexpr std::wstring_view ESCAPED_NEW_LINE = L"\\n";
constexpr char COMMENT = '#';
constexpr char ASSIGN = '=';
constexpr char LINE_END = '\n';
constexpr wchar_t SUBTAG_SEPARATOR = L'-';
constexpr wchar_t LANGUAGE_VARIABLE[] = L"DOWNLOADER_LANGUAGE";
constexpr DWORD LANGUAGE_VARIABLE_SIZE = 32;

using Catalog = std::unordered_map<std::string, std::wstring>;

struct State {
    std::shared_mutex mutex;
    bool loaded = false;
    std::wstring tag;
    Catalog texts;
};

State& state()
{
    static State instance;
    return instance;
}

std::string_view trimmed(std::string_view text)
{
    const size_t first = text.find_first_not_of(BLANKS);

    if (first == std::string_view::npos) {
        return {};
    }

    const size_t last = text.find_last_not_of(BLANKS);

    return text.substr(first, last - first + 1);
}

std::wstring unescaped(std::wstring value)
{
    size_t position = value.find(ESCAPED_NEW_LINE);

    while (position != std::wstring::npos) {
        value.replace(position, ESCAPED_NEW_LINE.size(), L"\n");
        position = value.find(ESCAPED_NEW_LINE, position + 1);
    }

    return value;
}

void addLine(Catalog& catalog, std::string_view rawLine)
{
    const std::string_view line = trimmed(rawLine);

    if (line.empty() || line.front() == COMMENT) {
        return;
    }

    const size_t assign = line.find(ASSIGN);

    if (assign == std::string_view::npos) {
        return;
    }

    const std::string key(trimmed(line.substr(0, assign)));
    catalog[key] = unescaped(fromUtf8(trimmed(line.substr(assign + 1))));
}

// .lang file: "key = text" per line, # starts a comment, \n becomes a line break.
Catalog parseCatalog(std::string_view text)
{
    if (text.starts_with(UTF8_BOM)) {
        text.remove_prefix(UTF8_BOM.size());
    }

    Catalog catalog;
    size_t start = 0;

    while (start < text.size()) {
        const size_t end = std::min(text.find(LINE_END, start), text.size());
        addLine(catalog, text.substr(start, end - start));
        start = end + 1;
    }

    return catalog;
}

std::string_view resourceText(HMODULE module, LPCWSTR type, LPCWSTR name)
{
    const HRSRC info = FindResourceW(module, name, type);

    if (info == nullptr) {
        return {};
    }

    const auto* bytes = static_cast<const char*>(LockResource(LoadResource(module, info)));

    return std::string_view(bytes, SizeofResource(module, info));
}

BOOL CALLBACK collectCatalog(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR target)
{
    Catalog catalog = parseCatalog(resourceText(module, type, name));

    if (catalog.contains(std::string(TAG_KEY))) {
        auto& catalogs = *std::bit_cast<std::map<std::wstring, Catalog>*>(target);
        catalogs[catalog.at(std::string(TAG_KEY))] = std::move(catalog);
    }

    return TRUE;
}

// Read once: the executable resources do not change.
const std::map<std::wstring, Catalog>& embeddedCatalogs()
{
    static const std::map<std::wstring, Catalog> catalogs = [] {
        std::map<std::wstring, Catalog> found;
        EnumResourceNamesW(nullptr, RESOURCE_TYPE, collectCatalog, std::bit_cast<LONG_PTR>(&found));

        return found;
    }();

    return catalogs;
}

std::wstring lowered(std::wstring_view text)
{
    std::wstring result(text);
    std::transform(result.begin(), result.end(), result.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });

    return result;
}

std::wstring primarySubtag(std::wstring_view tag)
{
    return lowered(tag.substr(0, tag.find(SUBTAG_SEPARATOR)));
}

// "pt-br" finds "pt-BR"; otherwise the first language with the same prefix ("pt-PT" finds "pt-BR").
std::wstring matchLanguage(std::wstring_view wanted)
{
    const std::map<std::wstring, Catalog>& catalogs = embeddedCatalogs();

    for (const auto& [tag, catalog] : catalogs) {
        if (lowered(tag) == lowered(wanted)) {
            return tag;
        }
    }

    for (const auto& [tag, catalog] : catalogs) {
        if (primarySubtag(tag) == primarySubtag(wanted)) {
            return tag;
        }
    }

    return {};
}

std::vector<std::wstring> preferredUiLanguages()
{
    ULONG count = 0;
    ULONG size = 0;

    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) || size == 0) {
        return {};
    }

    std::wstring buffer(size, L'\0');

    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size)) {
        return {};
    }

    std::vector<std::wstring> languages;

    for (const wchar_t* item = buffer.c_str(); *item != L'\0'; item += wcslen(item) + 1) {
        languages.emplace_back(item);
    }

    return languages;
}

// DOWNLOADER_LANGUAGE=es forces a language without touching the options (tests and translators).
std::wstring forcedLanguage()
{
    wchar_t buffer[LANGUAGE_VARIABLE_SIZE] = {};
    const DWORD length = GetEnvironmentVariableW(LANGUAGE_VARIABLE, buffer, LANGUAGE_VARIABLE_SIZE);

    if (length == 0 || length >= LANGUAGE_VARIABLE_SIZE) {
        return {};
    }

    return std::wstring(buffer, length);
}

void loadLanguage(State& current, std::wstring tag)
{
    const std::wstring forced = forcedLanguage();

    if (!forced.empty()) {
        tag = forced;
    }

    std::wstring chosen = matchLanguage(tag);

    if (tag.empty() || chosen.empty()) {
        chosen = systemLanguage();
    }

    const std::map<std::wstring, Catalog>& catalogs = embeddedCatalogs();
    current.texts.clear();

    if (catalogs.contains(std::wstring(DEFAULT_LANGUAGE))) {
        current.texts = catalogs.at(std::wstring(DEFAULT_LANGUAGE));
    }

    if (catalogs.contains(chosen)) {
        for (const auto& [key, text] : catalogs.at(chosen)) {
            current.texts[key] = text;
        }
    }

    current.tag = chosen;
    current.loaded = true;
}

}  // namespace

std::vector<LanguageInfo> availableLanguages()
{
    std::vector<LanguageInfo> languages;

    for (const auto& [tag, catalog] : embeddedCatalogs()) {
        std::wstring name = tag;

        if (catalog.contains(std::string(NAME_KEY))) {
            name = catalog.at(std::string(NAME_KEY));
        }

        languages.push_back(LanguageInfo{tag, name});
    }

    return languages;
}

std::wstring systemLanguage()
{
    for (const std::wstring& language : preferredUiLanguages()) {
        const std::wstring match = matchLanguage(language);

        if (!match.empty()) {
            return match;
        }
    }

    return std::wstring(DEFAULT_LANGUAGE);
}

void useLanguage(const std::wstring& tag)
{
    State& current = state();
    const std::unique_lock lock(current.mutex);
    loadLanguage(current, tag);
}

std::wstring currentLanguage()
{
    tr({});
    State& current = state();
    const std::shared_lock lock(current.mutex);

    return current.tag;
}

std::wstring tr(std::string_view key)
{
    State& current = state();
    {
        const std::shared_lock lock(current.mutex);

        if (current.loaded) {
            const auto found = current.texts.find(std::string(key));

            if (found == current.texts.end()) {
                return fromUtf8(key);
            }

            return found->second;
        }
    }

    // Nobody chose a language yet: use the Windows one.
    useLanguage({});

    return tr(key);
}

}  // namespace dl
