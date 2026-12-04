#ifndef DOWNLOADER_TESTS_TEST_FILES_H
#define DOWNLOADER_TESTS_TEST_FILES_H

#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <string_view>

// Pasta temporária própria de um teste, apagada no fim.
class TempFolder {
public:
    TempFolder()
    {
        std::random_device random;
        m_path = std::filesystem::temp_directory_path() / ("downloader-test-" + std::to_string(random()));
        std::filesystem::create_directories(m_path);
    }

    ~TempFolder()
    {
        std::error_code ignored;
        std::filesystem::remove_all(m_path, ignored);
    }

    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;

    std::wstring path() const
    {
        return m_path.wstring();
    }

    std::wstring file(std::wstring_view name) const
    {
        return (m_path / name).wstring();
    }

    void write(std::wstring_view name, std::string_view content) const
    {
        std::ofstream stream(m_path / name, std::ios::binary);
        stream << content;
    }

    std::string read(std::wstring_view name) const
    {
        std::ifstream stream(m_path / name, std::ios::binary);

        return std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }

private:
    std::filesystem::path m_path;
};

#endif  // DOWNLOADER_TESTS_TEST_FILES_H
