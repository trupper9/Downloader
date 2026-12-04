#ifndef DOWNLOADER_CORE_PART_FILE_H
#define DOWNLOADER_CORE_PART_FILE_H

#include <windows.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>

namespace dl {

// Arquivo parcial (.dlpart) com escrita posicional segura entre threads.
// Fica esparso para que escrever no meio de um arquivo grande não obrigue o NTFS
// a preencher com zeros tudo o que vem antes (isso trava o disco em arquivos de GBs).
class PartFile {
public:
    PartFile() = default;
    ~PartFile();
    PartFile(const PartFile&) = delete;
    PartFile& operator=(const PartFile&) = delete;

    bool create(const std::wstring& path, uint64_t size);  // apaga o conteúdo anterior
    bool openExisting(const std::wstring& path);
    bool writeAt(uint64_t offset, const uint8_t* data, uint64_t length);
    bool flush();
    bool truncate();
    void close();
    bool isOpen() const;
    std::wstring lastError() const;

private:
    bool open(const std::wstring& path, DWORD disposition);
    bool fail(std::string_view stepKey);  // chave do passo em Localization

    HANDLE m_file = INVALID_HANDLE_VALUE;
    mutable std::mutex m_errorMutex;  // várias conexões gravam ao mesmo tempo
    std::wstring m_lastError;
};

// Espaço livre no volume de `directory`, ou 0 se não der para consultar.
uint64_t freeDiskSpace(const std::wstring& directory);
bool fileExists(const std::wstring& path);
std::wstring joinPath(const std::wstring& directory, const std::wstring& fileName);

// "nome.ext" -> "nome (1).ext", "nome (2).ext"... até achar um nome que `isTaken` recuse.
template <typename Predicate>
std::wstring uniqueFileName(const std::wstring& fileName, Predicate isTaken);

}  // namespace dl

#include "PartFile.inl"

#endif  // DOWNLOADER_CORE_PART_FILE_H
