#include "StateFile.h"

#include "Text.h"

#include <windows.h>

#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>

namespace dl {

namespace {

constexpr std::wstring_view FORMAT_TAG = L"dlstate-1";
constexpr wchar_t KEY_SEPARATOR = L'=';

using FieldReader = std::function<void(ResumeState&, const std::wstring&)>;

void readSegment(ResumeState& state, const std::wstring& value)
{
    std::wistringstream fields(value);
    Segment segment;
    fields >> segment.start >> segment.position >> segment.end;

    if (fields.fail()) {
        return;
    }

    state.segments.push_back(segment);
}

const std::map<std::wstring, FieldReader>& fieldReaders()
{
    static const std::map<std::wstring, FieldReader> readers = {
        {L"url", [](ResumeState& state, const std::wstring& value) { state.url = value; }},
        {L"size", [](ResumeState& state, const std::wstring& value) { state.totalSize = parseUnsigned(value).value_or(0); }},
        {L"etag", [](ResumeState& state, const std::wstring& value) { state.etag = value; }},
        {L"last-modified", [](ResumeState& state, const std::wstring& value) { state.lastModified = value; }},
        {L"segment", readSegment},
    };

    return readers;
}

}  // namespace

bool writeKeyValueFile(const std::wstring& path, const KeyValueLines& lines)
{
    std::string content;

    for (const auto& [key, value] : lines) {
        content += toUtf8(key);
        content += static_cast<char>(KEY_SEPARATOR);
        content += toUtf8(value);
        content += '\n';
    }

    const std::wstring temporary = path + L".tmp";
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        file.write(content.data(), static_cast<std::streamsize>(content.size()));
        file.flush();

        if (!file) {
            return false;
        }
    }

    return MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
}

std::optional<KeyValueLines> readKeyValueFile(const std::wstring& path)
{
    std::ifstream file(path, std::ios::binary);

    if (!file) {
        return std::nullopt;
    }

    KeyValueLines lines;
    std::string line;

    while (std::getline(file, line)) {
        const std::wstring text = fromUtf8(line);
        const size_t separator = text.find(KEY_SEPARATOR);

        if (separator == std::wstring::npos) {
            continue;
        }

        lines.emplace_back(text.substr(0, separator), trim(text.substr(separator + 1)));
    }

    return lines;
}

bool saveResumeState(const std::wstring& path, const ResumeState& state)
{
    KeyValueLines lines = {
        {L"format", std::wstring(FORMAT_TAG)},
        {L"url", state.url},
        {L"size", std::to_wstring(state.totalSize)},
        {L"etag", state.etag},
        {L"last-modified", state.lastModified},
    };

    for (const Segment& segment : state.segments) {
        lines.emplace_back(L"segment", std::format(L"{} {} {}", segment.start, segment.position, segment.end));
    }

    return writeKeyValueFile(path, lines);
}

std::optional<ResumeState> loadResumeState(const std::wstring& path)
{
    const std::optional<KeyValueLines> lines = readKeyValueFile(path);

    if (!lines || lines->empty() || lines->front().second != FORMAT_TAG) {
        return std::nullopt;
    }

    ResumeState state;
    const auto& readers = fieldReaders();

    for (const auto& [key, value] : *lines) {
        const auto reader = readers.find(key);

        if (reader == readers.end()) {
            continue;
        }

        reader->second(state, value);
    }

    if (state.totalSize == 0) {
        return std::nullopt;
    }

    return state;
}

}  // namespace dl
