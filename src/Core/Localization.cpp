#include "Localization.h"

#include "Environment.h"
#include "Text.h"

#include <windows.h>

#include <algorithm>
#include <bit>
#include <map>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <unordered_map>

namespace dl {

namespace {

constexpr const wchar_t* RESOURCE_TYPE = L"LANG";
constexpr std::string_view TAG_KEY = "language.tag";
constexpr std::string_view NAME_KEY = "language.name";
constexpr std::string_view UTF8_BOM = "\xEF\xBB\xBF";
constexpr std::string_view BLANKS = " \t\r";
constexpr std::wstring_view ESCAPED_NEW_LINE = L"\\n";
constexpr char COMMENT = '#';
constexpr char ASSIGN = '=';
constexpr char LINE_END = '\n';
constexpr wchar_t SUBTAG_SEPARATOR = L'-';
constexpr std::wstring_view LANGUAGE_VARIABLE = L"DOWNLOADER_LANGUAGE";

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
    HRSRC info = FindResourceW(module, name, type);

    if (info == nullptr) {
        return {};
    }

    const auto* bytes = static_cast<const char*>(LockResource(LoadResource(module, info)));

    return {bytes, SizeofResource(module, info)};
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
    std::ranges::transform(result, result.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });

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

    if ((GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) == 0) || size == 0) {
        return {};
    }

    std::wstring buffer(size, L'\0');

    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size) == 0) {
        return {};
    }

    // A list of names, each one ending with a zero, and an empty name at the end.
    std::vector<std::wstring> languages;
    size_t start = 0;
    size_t end = buffer.find(L'\0', start);

    while (end != std::wstring::npos && end > start) {
        languages.push_back(buffer.substr(start, end - start));
        start = end + 1;
        end = buffer.find(L'\0', start);
    }

    return languages;
}

// DOWNLOADER_LANGUAGE=es forces a language without touching the options (tests and translators).
std::wstring forcedLanguage()
{
    return environmentValue(std::wstring(LANGUAGE_VARIABLE));
}

void loadLanguage(State& current, std::wstring tag)
{
    std::wstring forced = forcedLanguage();

    if (!forced.empty()) {
        tag = std::move(forced);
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

// Text of the key once a language is loaded; empty before that.
std::optional<std::wstring> loadedText(std::string_view key)
{
    State& current = state();
    const std::shared_lock lock(current.mutex);

    if (!current.loaded) {
        return std::nullopt;
    }

    const auto found = current.texts.find(std::string(key));

    if (found == current.texts.end()) {
        return fromUtf8(key);
    }

    return found->second;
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

        languages.push_back(LanguageInfo{.tag = tag, .name = name});
    }

    return languages;
}

std::wstring systemLanguage()
{
    for (const std::wstring& language : preferredUiLanguages()) {
        std::wstring match = matchLanguage(language);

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
    std::optional<std::wstring> text = loadedText(key);

    if (text) {
        return *std::move(text);
    }

    // Nobody chose a language yet: use the Windows one.
    useLanguage({});

    return loadedText(key).value_or(fromUtf8(key));
}

}  // namespace dl
